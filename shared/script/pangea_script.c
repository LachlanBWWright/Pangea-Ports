#include "pangea_script.h"
#include "pangea_presentation.h"
#include "pangea_script_contract.h"
#include "pangea_script_backend.h"
#include "pangea_script_native_cost.h"
#include "pangea_script_trace.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE
#endif

#define PANGEA_SCRIPT_ERROR_CAPACITY 512
#define PANGEA_SCRIPT_PATH_CAPACITY 260
#define PANGEA_SCRIPT_CONFIG_CAPACITY 65536
#define PANGEA_SCRIPT_MAX_REMAPS 64
#define PANGEA_SCRIPT_MAX_LEVEL_SETTINGS 64
#define PANGEA_SCRIPT_MAX_ASSET_DEPENDENCIES 64
#define PANGEA_SCRIPT_MAX_NATIVE_ITEMS 256
#define PANGEA_SCRIPT_NATIVE_ID_CAPACITY 96
#define PANGEA_SCRIPT_NATIVE_CATEGORY_CAPACITY 32
#define PANGEA_SCRIPT_NATIVE_DEPENDENCY_CAPACITY 260
#define PANGEA_SCRIPT_MAX_CUSTOM_OBJECTS 64
#define PANGEA_SCRIPT_MAX_TERRAIN_REPLACEMENTS 128
#define PANGEA_SCRIPT_MAX_MAP_REPLACEMENTS 128
#define PANGEA_SCRIPT_MAX_OBJECTS PANGEA_SCRIPT_OBJECT_CAPACITY
#define PANGEA_SCRIPT_MAX_OBJECT_TAGS 8
#define PANGEA_SCRIPT_MAX_TRIGGER_CONTACTS 512
#define PANGEA_SCRIPT_OBJECT_TYPE_CAPACITY 96
#define PANGEA_SCRIPT_OBJECT_TAG_CAPACITY 64

#include "pangea_script_config.h"

typedef struct RegisteredObject
{
	bool active;
	bool enabled;
	bool destroying;
	bool scriptControlled;
	bool scriptCreated;
	bool attached;
	bool attachmentOriginalControl;
	PangeaScriptObjectHandle attachmentParent;
	int attachmentJoint;
	PangeaScriptVector3 attachmentOffset;
	uint32_t generation;
	void* nativeObject;
	const PangeaScriptObjectOps* ops;
	char objectTypeStorage[PANGEA_SCRIPT_OBJECT_TYPE_CAPACITY];
	char definitionIdStorage[PANGEA_SCRIPT_OBJECT_TYPE_CAPACITY];
	char tagStorage[PANGEA_SCRIPT_MAX_OBJECT_TAGS][PANGEA_SCRIPT_OBJECT_TAG_CAPACITY];
	const char* objectType;
	const char* definitionId;
	const char* tags[PANGEA_SCRIPT_MAX_OBJECT_TAGS];
	int tagCount;
	PangeaScriptCapabilityLevel capabilityLevel;
	PangeaScriptObjectSource source;
	PangeaScriptObjectHandle owner;
	bool hasOwner;
	bool dead;
	bool deathNotified;
	bool kinematicVelocity;
	PangeaScriptVector3 kinematicDelta;
	const char* removalReason;
	uint32_t controlToken;
	bool controlOriginal;
	bool controlHasOpacity;
	float controlOpacity;
	PangeaScriptObjectHandle controlOwner;
} RegisteredObject;

static PangeaScriptObjectNotice gObjectNotices[PANGEA_SCRIPT_MAX_OBJECTS * 2];
static unsigned gNoticeRead, gNoticeWrite;
static bool gNoticeOverflow;
static const char* gRemovalReason;
static PangeaScriptPlayerRelations gObservedRelations[64];
static void observe_player_relations(void);

static void queue_object_notice(PangeaScriptObjectHandle handle, bool death, const char* reason)
{
	unsigned capacity = sizeof(gObjectNotices) / sizeof(gObjectNotices[0]);
	if (gNoticeWrite - gNoticeRead >= capacity) { gNoticeOverflow=true; return; }
	gObjectNotices[gNoticeWrite++ % capacity] = (PangeaScriptObjectNotice){.object=handle, .death=death, .reason=reason};
}

void PangeaScript_NotifyInteraction(const char* event, int playerNum, PangeaScriptObjectHandle object)
{
	static const char* names[] = {"carried", "dropped", "delivered", "mounted", "dismounted"};
	if (!event || playerNum < 0 || !object.id) return;
	for (unsigned i = 0; i < sizeof(names)/sizeof(names[0]); i++)
	{
		if (strcmp(event, names[i])) continue;
		if (playerNum < 64)
		{
			if (!strcmp(event,"carried")) gObservedRelations[playerNum].carried=object;
			if (!strcmp(event,"dropped") || !strcmp(event,"delivered")) gObservedRelations[playerNum].carried=(PangeaScriptObjectHandle){0};
			if (!strcmp(event,"mounted")) gObservedRelations[playerNum].mounted=object;
			if (!strcmp(event,"dismounted")) gObservedRelations[playerNum].mounted=(PangeaScriptObjectHandle){0};
		}
		unsigned capacity = sizeof(gObjectNotices)/sizeof(gObjectNotices[0]);
		if (gNoticeWrite-gNoticeRead < capacity)
			gObjectNotices[gNoticeWrite++ % capacity] = (PangeaScriptObjectNotice){.object=object, .event=names[i], .playerNum=playerNum, .reason="native"};
		else gNoticeOverflow=true;
		return;
	}
}

bool PangeaScript_PollObjectNotice(PangeaScriptObjectNotice* output)
{
	if (!output || gNoticeRead == gNoticeWrite) return false;
	*output = gObjectNotices[gNoticeRead++ % (sizeof(gObjectNotices) / sizeof(gObjectNotices[0]))];
	return true;
}

bool PangeaScript_HasObjectNotices(void)
{
	return gNoticeRead!=gNoticeWrite;
}

static void observe_object_death(PangeaScriptObjectHandle handle, RegisteredObject* object)
{
	if (!object->deathNotified && !strcmp(PangeaScript_GetObjectLifeState(handle), "dead"))
	{
		object->deathNotified = true;
		queue_object_notice(handle, true, "killed");
	}
}

static void apply_scripted_hit(const PangeaScriptWeaponHitContext* context, PangeaScriptWeaponHitResult* result);

static PangeaScriptGameInfo gGameInfo;
static char gStartupScriptPath[PANGEA_SCRIPT_PATH_CAPACITY];
static char gActiveScriptPath[PANGEA_SCRIPT_PATH_CAPACITY];
static bool gConfigLoaded;
static char gConfigPath[PANGEA_SCRIPT_PATH_CAPACITY] = "Data/Scripts/config/levels.json";
static char gLastError[PANGEA_SCRIPT_ERROR_CAPACITY];
static char gLastRuntimeError[PANGEA_SCRIPT_ERROR_CAPACITY];
static int gErrorCount;
static int gCommandRejectionCount;
static int gCallbackFailureCount;
static PangeaScriptStatus gLastStatus = PANGEA_SCRIPT_NOT_ENABLED;
static bool gInitialized;
static bool gScriptLoaded;
static bool gRetiringRuntime;
static uint32_t gRuntimeFingerprint;
static PangeaScriptBackend* gBackend;
static ItemRemap gItemRemaps[PANGEA_SCRIPT_MAX_REMAPS];
static int gItemRemapCount;
static LevelSetting gLevelSettings[PANGEA_SCRIPT_MAX_LEVEL_SETTINGS];
static int gLevelSettingCount;
static PangeaScriptAssetDependency gLevelAssetDependencies[PANGEA_SCRIPT_MAX_ASSET_DEPENDENCIES];
static int gLevelAssetDependencyCount;
static PangeaScriptNativeItem gNativeItems[PANGEA_SCRIPT_MAX_NATIVE_ITEMS];
static PangeaScriptNativeActorRequirements gNativeActorRequirements[PANGEA_SCRIPT_MAX_NATIVE_ITEMS];
static PangeaScriptNativeModelRequirement gNativeModelRequirements[PANGEA_SCRIPT_MAX_NATIVE_ITEMS][PANGEA_SCRIPT_MAX_NATIVE_MODEL_REQUIREMENTS];
typedef struct NativeItemStrings
{
	char id[PANGEA_SCRIPT_NATIVE_ID_CAPACITY];
	char category[PANGEA_SCRIPT_NATIVE_CATEGORY_CAPACITY];
	char dependencySummary[PANGEA_SCRIPT_NATIVE_DEPENDENCY_CAPACITY];
} NativeItemStrings;
static NativeItemStrings gNativeItemStrings[PANGEA_SCRIPT_MAX_NATIVE_ITEMS];
static NativeItemStrings gPendingNativeItemStrings[PANGEA_SCRIPT_MAX_NATIVE_ITEMS];
static int gNativeItemCount;
static PangeaScriptCustomObjectDefinition gCustomObjects[PANGEA_SCRIPT_MAX_CUSTOM_OBJECTS];
static int gCustomObjectCount;
static PangeaScriptTerrainReplacement gTerrainReplacements[PANGEA_SCRIPT_MAX_TERRAIN_REPLACEMENTS];
static int gTerrainReplacementCount;
static PangeaScriptMapReplacement gMapReplacements[PANGEA_SCRIPT_MAX_MAP_REPLACEMENTS];
static int gMapReplacementCount;
static PangeaScriptSplineReplacement gSplineReplacements[PANGEA_CONFIG_MAX_SPLINE_REPLACEMENTS];
static int gSplineReplacementCount;
static PangeaConfig gParsedConfig;
static const PangeaConfig* gStagingConfig;
static RegisteredObject gRegisteredObjects[PANGEA_SCRIPT_MAX_OBJECTS];
static int gBudgetExceededCount;
static int gHooksCalledCount;
static int gConsecutiveHookFailures;
static bool gScriptsDisabled;
static bool gNetworkedMode;
static bool gRulesScriptControlled;
static PangeaScriptFrameContext gCurrentCallbackFrame;
static bool gHasCurrentCallbackFrame;
static PangeaScriptFrameContext gLastFrameContext;
static bool gHasLastFrameContext;
static PangeaScriptObjectHandle gCurrentCallbackObject;
static bool gHasCurrentCallbackObject;
static PangeaScriptObjectFrameResult* gCurrentObjectFrameResult;
static void reset_level_config_objects(const PangeaScriptFrameContext* frame);

typedef struct PangeaScriptDeferredDeletion
{
	bool active;
	int levelNum;
	PangeaScriptObjectHandle handle;
} PangeaScriptDeferredDeletion;

static PangeaScriptDeferredDeletion gDeferredDeletions[PANGEA_SCRIPT_DEFERRED_ACTION_CAPACITY];

typedef struct PangeaScriptTriggerContact
{
	bool active;
	PangeaScriptObjectHandle self;
	PangeaScriptObjectHandle other;
	int levelNum;
	unsigned int lastFrame;
	unsigned int sideBits;
} PangeaScriptTriggerContact;

static PangeaScriptTriggerContact gTriggerContacts[PANGEA_SCRIPT_MAX_TRIGGER_CONTACTS];

static bool copy_string(char* dest, size_t destSize, const char* source);
static PangeaScriptStatus call_object_event(PangeaScriptObjectHandle handle, const PangeaScriptFrameContext* frameContext, const char* event, bool hasEventValue, int eventValue, PangeaScriptObjectHandle other, bool hasOther, unsigned int sideBits, PangeaScriptObjectFrameResult* outResult);

static uint32_t fingerprint_bytes(uint32_t hash, const unsigned char* bytes, size_t size)
{
	for (size_t index = 0; index < size; index++)
		hash = (hash ^ bytes[index]) * 0x01000193u;
	return hash;
}

static uint32_t fingerprint_u32(uint32_t hash, uint32_t value)
{
	for (int byte = 0; byte < 4; byte++)
	{
		hash = (hash ^ (unsigned char)(value & 0xffu)) * 0x01000193u;
		value >>= 8;
	}
	return hash;
}

static uint32_t compute_runtime_fingerprint(const char* gameId, const unsigned char* source, size_t sourceSize)
{
	uint32_t hash = 0x811c9dc5u;
	if (gameId)
		hash = fingerprint_bytes(hash, (const unsigned char*)gameId, strlen(gameId));
	hash = fingerprint_u32(hash, PANGEA_SCRIPT_CONTRACT_VERSION);
	hash = fingerprint_u32(hash, PANGEA_SCRIPT_API_VERSION);
	return fingerprint_bytes(hash, source, sourceSize);
}

static bool default_persistence_path(const char* key, char* outPath, size_t capacity)
{
	if (!key || !key[0] || !outPath || capacity == 0)
		return false;
	for (const char* cursor = key; *cursor; cursor++)
	{
		const unsigned char character = (unsigned char)*cursor;
		const bool valid = (character >= 'a' && character <= 'z') ||
			(character >= 'A' && character <= 'Z') ||
			(character >= '0' && character <= '9') || character == '_' || character == '-' || character == '.';
		if (!valid)
			return false;
	}
	const int written = snprintf(outPath, capacity,
#ifdef __EMSCRIPTEN__
		"Data/Scripts/persistence/.pangea-persistence-%s.bin",
#else
		"Data/Scripts/.pangea-persistence-%s.bin",
#endif
		key);
	return written > 0 && (size_t)written < capacity;
}

static PangeaScriptStatus default_load_persistent(const char* key, unsigned char* outData, int capacity, int* outSize)
{
	char path[PANGEA_SCRIPT_PATH_CAPACITY + 64];
	FILE* file;
	size_t size;
	if (!outData || capacity <= 0 || !outSize || !default_persistence_path(key, path, sizeof(path)))
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	*outSize = 0;
	file = fopen(path, "rb");
	if (!file)
		return PANGEA_SCRIPT_FILE_NOT_FOUND;
	size = fread(outData, 1, (size_t)capacity, file);
	if (ferror(file) || !feof(file))
	{
		fclose(file);
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	}
	fclose(file);
	*outSize = (int)size;
	return PANGEA_SCRIPT_OK;
}

static PangeaScriptStatus default_save_persistent(const char* key, const unsigned char* data, int size)
{
	char path[PANGEA_SCRIPT_PATH_CAPACITY + 64];
	char temporaryPath[PANGEA_SCRIPT_PATH_CAPACITY + 68];
	FILE* file;
	size_t written;
	int closeStatus;
	if (!default_persistence_path(key, path, sizeof(path)) || size < 0)
		return PANGEA_SCRIPT_BAD_ARGUMENT;
#ifdef __EMSCRIPTEN__
	EM_ASM({ FS.mkdirTree("Data/Scripts/persistence"); });
#endif
	if (size == 0)
		return remove(path) == 0 || errno == ENOENT ? PANGEA_SCRIPT_OK : PANGEA_SCRIPT_RUNTIME_ERROR;
	if (!data)
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	const int temporaryLength = snprintf(temporaryPath, sizeof(temporaryPath), "%s.tmp", path);
	if (temporaryLength <= 0 || (size_t)temporaryLength >= sizeof(temporaryPath))
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	file = fopen(temporaryPath, "wb");
	if (!file)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	written = fwrite(data, 1, (size_t)size, file);
	closeStatus = fclose(file);
	if (written != (size_t)size || closeStatus != 0)
	{
		(void)remove(temporaryPath);
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	}
	if (rename(temporaryPath, path) != 0)
	{
		(void)remove(temporaryPath);
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	}
	return PANGEA_SCRIPT_OK;
}

static bool is_safe_script_path(const char* path)
{
	return path && path[0] != '/' && path[0] != '\\' && strchr(path, ':') == NULL &&
		strstr(path, "..") == NULL && strchr(path, '\\') == NULL;
}

static bool is_script_data_path(const char* path)
{
	static const char prefix[] = "Data/Scripts/";
	const size_t prefixLength = sizeof(prefix) - 1;

	return is_safe_script_path(path) && strncmp(path, prefix, prefixLength) == 0 &&
		path[prefixLength] != '\0';
}

static bool same_object_handle(PangeaScriptObjectHandle left, PangeaScriptObjectHandle right)
{
	return left.id == right.id && left.generation == right.generation;
}

static void clear_trigger_contacts_for_handle(PangeaScriptObjectHandle handle)
{
	for (int i = 0; i < PANGEA_SCRIPT_MAX_TRIGGER_CONTACTS; i++)
	{
		PangeaScriptTriggerContact* contact = &gTriggerContacts[i];
		// Surviving triggers retire a deleted counterpart through triggerExit at expiry.
		if (contact->active && same_object_handle(contact->self, handle))
			contact->active = false;
	}
}

static bool record_trigger_contact(PangeaScriptObjectHandle self, PangeaScriptObjectHandle other, unsigned int sideBits, const PangeaScriptFrameContext* frameContext)
{
	PangeaScriptTriggerContact* freeContact = NULL;
	for (int i = 0; i < PANGEA_SCRIPT_MAX_TRIGGER_CONTACTS; i++)
	{
		PangeaScriptTriggerContact* contact = &gTriggerContacts[i];
		if (!contact->active)
		{
			if (!freeContact) freeContact = contact;
			continue;
		}
		if (contact->levelNum != frameContext->levelNum ||
			(frameContext->frameNum < contact->lastFrame ||
			 frameContext->frameNum - contact->lastFrame > 1U))
		{
			contact->active = false;
			if (!freeContact) freeContact = contact;
			continue;
		}
		if (!same_object_handle(contact->self, self) || !same_object_handle(contact->other, other))
			continue;

		contact->levelNum = frameContext->levelNum;
		contact->lastFrame = frameContext->frameNum;
		contact->sideBits = sideBits;
		return true;
	}

	if (!freeContact)
		return false;
	freeContact->active = true;
	freeContact->self = self;
	freeContact->other = other;
	freeContact->levelNum = frameContext->levelNum;
	freeContact->lastFrame = frameContext->frameNum;
	freeContact->sideBits = sideBits;
	return false;
}

#define PANGEA_SCRIPT_COMMAND_DESCRIPTOR_ENTRY(id, capability, authority, phase, validation) \
	{id, capability, authority, phase, validation},
static const PangeaScriptCommandDescriptor gCommandDescriptors[] = {
	PANGEA_SCRIPT_COMMAND_DESCRIPTOR_LIST(PANGEA_SCRIPT_COMMAND_DESCRIPTOR_ENTRY)
};
#undef PANGEA_SCRIPT_COMMAND_DESCRIPTOR_ENTRY

#define PANGEA_SCRIPT_EVENT_DESCRIPTOR_ENTRY(id, phase, payload, result) \
	{id, phase, payload, result},
static const PangeaScriptEventDescriptor gEventDescriptors[] = {
	PANGEA_SCRIPT_EVENT_DESCRIPTOR_LIST(PANGEA_SCRIPT_EVENT_DESCRIPTOR_ENTRY)
};
#undef PANGEA_SCRIPT_EVENT_DESCRIPTOR_ENTRY

#define PANGEA_SCRIPT_OBJECT_EVENT_DESCRIPTOR_ENTRY(id, handler, phase, cleanup, statePolicy, invalidatesHandle) \
	{id, handler, phase, cleanup, statePolicy, invalidatesHandle},
static const PangeaScriptObjectEventDescriptor gObjectEventDescriptors[] = {
	PANGEA_SCRIPT_OBJECT_EVENT_DESCRIPTOR_LIST(PANGEA_SCRIPT_OBJECT_EVENT_DESCRIPTOR_ENTRY)
};
#undef PANGEA_SCRIPT_OBJECT_EVENT_DESCRIPTOR_ENTRY

#define PANGEA_SCRIPT_MAX_SCRIPTED_OBJECTS PANGEA_SCRIPT_OBJECT_CAPACITY

typedef struct ScriptedObjectState
{
	bool active;
	PangeaScriptVector3 position;
	PangeaScriptVector3 velocity;
	PangeaScriptVector3 rotation;
	float scale;
	int animation;
	float animationSpeed;
	float animationBlendSeconds;
	bool collisionEnabled;
	char animationName[64];
	char id[64];
} ScriptedObjectState;

static ScriptedObjectState gScriptedObjects[PANGEA_SCRIPT_MAX_SCRIPTED_OBJECTS];
static int gScriptedObjectCount;
static void emit_native_inspector(const PangeaScriptFrameContext* context);

static void clear_registered_object(RegisteredObject* object);
static const PangeaScriptObjectOps kScriptedOps;

static void release_scripted_object_state(RegisteredObject* object)
{
	if (!object || object->ops != &kScriptedOps)
		return;

	for (int i = 0; i < PANGEA_SCRIPT_MAX_SCRIPTED_OBJECTS; i++)
	{
		if (object->nativeObject != &gScriptedObjects[i] || !gScriptedObjects[i].active)
			continue;
		gScriptedObjects[i].active = false;
		if (gScriptedObjectCount > 0)
			gScriptedObjectCount--;
		return;
	}
}

static bool ScriptedGetPosition(void* nativeObject, PangeaScriptVector3* outPosition)
{
	ScriptedObjectState* state = (ScriptedObjectState*) nativeObject;
	if (!state || !outPosition) return false;
	*outPosition = state->position;
	return true;
}

static bool ScriptedSetPosition(void* nativeObject, const PangeaScriptVector3* position)
{
	ScriptedObjectState* state = (ScriptedObjectState*) nativeObject;
	if (!state || !position) return false;
	state->position = *position;
	return true;
}

static bool ScriptedSetVelocity(void* nativeObject, const PangeaScriptVector3* velocity)
{
	ScriptedObjectState* state = (ScriptedObjectState*) nativeObject;
	if (!state || !velocity) return false;
	state->velocity = *velocity;
	return true;
}

static bool ScriptedGetVelocity(void* nativeObject, PangeaScriptVector3* outVelocity)
{
	ScriptedObjectState* state = (ScriptedObjectState*) nativeObject;
	if (!state || !outVelocity) return false;
	*outVelocity = state->velocity;
	return true;
}

static bool ScriptedSetRotation(void* nativeObject, const PangeaScriptVector3* rotation)
{
	ScriptedObjectState* state = (ScriptedObjectState*) nativeObject;
	if (!state || !rotation) return false;
	state->rotation = *rotation;
	return true;
}

static bool ScriptedGetRotation(void* nativeObject, PangeaScriptVector3* outRotation)
{
	ScriptedObjectState* state = (ScriptedObjectState*) nativeObject;
	if (!state || !outRotation) return false;
	*outRotation = state->rotation;
	return true;
}

static bool ScriptedSetScale(void* nativeObject, float scale)
{
	ScriptedObjectState* state = (ScriptedObjectState*) nativeObject;
	if (!state || !isfinite((double)scale) || scale <= 0.0f) return false;
	state->scale = scale;
	return true;
}

static bool ScriptedGetScale(void* nativeObject, float* outScale)
{
	ScriptedObjectState* state = (ScriptedObjectState*) nativeObject;
	if (!state || !outScale) return false;
	*outScale = state->scale;
	return true;
}

static bool ScriptedSetAnimation(void* nativeObject, int animation, float speed, float blendSeconds)
{
	ScriptedObjectState* state = (ScriptedObjectState*) nativeObject;
	if (!state || animation < 0) return false;
	state->animation = animation;
	state->animationSpeed = speed;
	state->animationBlendSeconds = blendSeconds;
	state->animationName[0] = '\0';
	return true;
}

static bool ScriptedGetAnimation(void* nativeObject, int* outAnimation)
{
	ScriptedObjectState* state = (ScriptedObjectState*) nativeObject;
	if (!state || !outAnimation) return false;
	*outAnimation = state->animation;
	return true;
}

static bool ScriptedGetAnimationSpeed(void* nativeObject, float* outSpeed)
{
	ScriptedObjectState* state = (ScriptedObjectState*) nativeObject;
	if (!state || !outSpeed) return false;
	*outSpeed = state->animationSpeed;
	return true;
}

static bool ScriptedGetActive(void* nativeObject, bool* outActive)
{
	ScriptedObjectState* state = (ScriptedObjectState*) nativeObject;
	if (!state || !outActive) return false;
	*outActive = state->active;
	return true;
}

static bool ScriptedGetCollisionEnabled(void* nativeObject, bool* outEnabled)
{
	ScriptedObjectState* state = (ScriptedObjectState*) nativeObject;
	if (!state || !outEnabled) return false;
	*outEnabled = state->collisionEnabled;
	return true;
}

static bool ScriptedSetAnimationNamed(void* nativeObject, const char* animation, float speed, float blendSeconds)
{
	ScriptedObjectState* state = (ScriptedObjectState*) nativeObject;
	if (!state || !animation || !animation[0]) return false;
	state->animation = -1;
	state->animationSpeed = speed;
	state->animationBlendSeconds = blendSeconds;
	snprintf(state->animationName, sizeof(state->animationName), "%s", animation);
	return true;
}

static bool ScriptedSetCollisionEnabled(void* nativeObject, bool enabled)
{
	ScriptedObjectState* state = (ScriptedObjectState*) nativeObject;
	if (!state) return false;
	state->collisionEnabled = enabled;
	return true;
}

static void ScriptedAdvance(ScriptedObjectState* state, float deltaSeconds)
{
	if (!state || !isfinite((double)deltaSeconds) || deltaSeconds < 0.0f) return;
	state->position.x += state->velocity.x * deltaSeconds;
	state->position.y += state->velocity.y * deltaSeconds;
	state->position.z += state->velocity.z * deltaSeconds;
}

static bool ScriptedDeleteObject(void* nativeObject)
{
	(void) nativeObject;
	return true;
}

static const PangeaScriptObjectOps kScriptedOps = {
	.getPosition = ScriptedGetPosition,
	.getVelocity = ScriptedGetVelocity,
	.getRotation = ScriptedGetRotation,
	.getScale = ScriptedGetScale,
	.getAnimation = ScriptedGetAnimation,
	.getAnimationSpeed = ScriptedGetAnimationSpeed,
	.getActive = ScriptedGetActive,
	.getCollisionEnabled = ScriptedGetCollisionEnabled,
	.setPosition = ScriptedSetPosition,
	.setVelocity = ScriptedSetVelocity,
	.setRotation = ScriptedSetRotation,
	.setScale = ScriptedSetScale,
	.setAnimation = ScriptedSetAnimation,
	.setAnimationNamed = ScriptedSetAnimationNamed,
	.setCollisionEnabled = ScriptedSetCollisionEnabled,
	.deleteObject = ScriptedDeleteObject
};

static void reset_objects(void)
{
	if (gBackend)
		PangeaScriptBackend_ResetObjectStates(gBackend);
	for (int i = 0; i < PANGEA_SCRIPT_MAX_OBJECTS; i++)
		clear_registered_object(&gRegisteredObjects[i]);
	for (int i = 0; i < PANGEA_SCRIPT_MAX_SCRIPTED_OBJECTS; i++)
		gScriptedObjects[i].active = false;
	gScriptedObjectCount = 0;
	memset(gTriggerContacts, 0, sizeof(gTriggerContacts));
	memset(gDeferredDeletions, 0, sizeof(gDeferredDeletions));
}

static bool is_scripted_object(const RegisteredObject* object)
{
	if (object->ops == &kScriptedOps)
		return true;
	for (int i = 0; i < object->tagCount; i++)
	{
		if (strcmp(object->tags[i], "customObject") == 0)
			return true;
	}
	return false;
}

static void reset_scripted_objects(const PangeaScriptFrameContext* frame)
{
	for (int i = 0; i < PANGEA_SCRIPT_MAX_OBJECTS; i++)
	{
		RegisteredObject* object = &gRegisteredObjects[i];
		if (!object->active || !is_scripted_object(object))
			continue;

		const PangeaScriptObjectHandle handle = {i + 1, object->generation};
		if (!PangeaScript_DeleteObject(handle))
			(void)PangeaScript_ApplyObjectLifecycle(handle, frame, PANGEA_SCRIPT_OBJECT_DESTROY);
	}
	if (gBackend)
		PangeaScriptBackend_ResetObjectStates(gBackend);
	memset(gTriggerContacts, 0, sizeof(gTriggerContacts));
	memset(gDeferredDeletions, 0, sizeof(gDeferredDeletions));
}

static void clear_level_settings(void)
{
	memset(gLevelSettings, 0, sizeof(gLevelSettings));
	gLevelSettingCount = 0;
	memset(gLevelAssetDependencies, 0, sizeof(gLevelAssetDependencies));
	gLevelAssetDependencyCount = 0;
	memset(gCustomObjects, 0, sizeof(gCustomObjects));
	gCustomObjectCount = 0;
	memset(gTerrainReplacements, 0, sizeof(gTerrainReplacements));
	gTerrainReplacementCount = 0;
	memset(gMapReplacements, 0, sizeof(gMapReplacements));
	gMapReplacementCount = 0;
	memset(gSplineReplacements, 0, sizeof(gSplineReplacements));
	gSplineReplacementCount = 0;
}



static const LevelSetting* find_level_setting(const char* key)
{
	if (!key || !key[0])
		return NULL;

	const LevelSetting* settings = gStagingConfig ? gStagingConfig->level.levelSettings : gLevelSettings;
	int count = gStagingConfig ? gStagingConfig->level.levelSettingCount : gLevelSettingCount;
	for (int i = 0; i < count; i++)
	{
		if (strcmp(settings[i].key, key) == 0)
			return &settings[i];
	}

	return NULL;
}



static void clear_registered_object(RegisteredObject* object)
{
	if (!object)
		return;

	object->active = false;
	object->enabled = false;
	object->destroying = false;
	object->scriptCreated = false;
	object->scriptControlled = false;
	object->nativeObject = NULL;
	object->dead = false;
	object->deathNotified = false;
	object->kinematicVelocity = false;
	object->kinematicDelta = (PangeaScriptVector3){0};
	object->removalReason = NULL;
	object->controlToken = 0;
	object->ops = NULL;
	object->source = (PangeaScriptObjectSource){0};
	object->owner = (PangeaScriptObjectHandle){0};
	object->hasOwner = false;
	memset(object->objectTypeStorage, 0, sizeof(object->objectTypeStorage));
	memset(object->definitionIdStorage, 0, sizeof(object->definitionIdStorage));
	memset(object->tagStorage, 0, sizeof(object->tagStorage));
	object->objectType = NULL;
	object->definitionId = NULL;
	object->tagCount = 0;
	memset(object->tags, 0, sizeof(object->tags));
	object->generation++;
	if (object->generation == 0)
		object->generation = 1;
}

static RegisteredObject* resolve_registered_object(PangeaScriptObjectHandle handle)
{
	if (handle.id <= 0 || handle.id > PANGEA_SCRIPT_MAX_OBJECTS)
		return NULL;

	RegisteredObject* object = &gRegisteredObjects[handle.id - 1];
	if (!object->active)
		return NULL;

	if (object->generation != handle.generation)
		return NULL;

	return object;
}

static RegisteredObject* resolve_object(PangeaScriptObjectHandle handle)
{
	RegisteredObject* object = resolve_registered_object(handle);
	return object && object->enabled ? object : NULL;
}

static bool is_supported_object_event(const char* event)
{
	static const char* const events[] = {
		"spawn",
		"update",
		"triggerEnter",
		"triggerStay",
		"triggerExit",
		"animationEvent",
		"animationComplete",
		"activate",
		"deactivate",
		"streamIn",
		"streamOut",
		"checkpointReset",
		"destroy",
	};

	if (!event || !event[0])
		return false;
	for (int i = 0; i < (int)(sizeof(events) / sizeof(events[0])); i++)
		if (strcmp(event, events[i]) == 0)
			return true;
	return false;
}

static bool object_event_allows_position_fallback(const char* event)
{
	static const char* const lifecycleEvents[] = {
		"activate",
		"deactivate",
		"streamIn",
		"streamOut",
		"checkpointReset",
		"destroy",
	};

	if (!event)
		return false;
	for (int i = 0; i < (int)(sizeof(lifecycleEvents) / sizeof(lifecycleEvents[0])); i++)
		if (strcmp(event, lifecycleEvents[i]) == 0)
			return true;
	return false;
}

static void configure_registered_object(RegisteredObject* object, const PangeaScriptObjectRegistration* registration, bool preserveSource)
{
	object->active = true;
	object->enabled = true;
	object->nativeObject = registration->nativeObject;
	object->ops = registration->ops;
	if (!preserveSource)
	{
		object->source = (PangeaScriptObjectSource){0};
		object->scriptCreated = false;
	}
	memset(object->objectTypeStorage, 0, sizeof(object->objectTypeStorage));
	if (registration->objectType && copy_string(object->objectTypeStorage, sizeof(object->objectTypeStorage), registration->objectType))
		object->objectType = object->objectTypeStorage;
	else
		object->objectType = NULL;
	object->tagCount = registration->tagCount;
	memset(object->definitionIdStorage, 0, sizeof(object->definitionIdStorage));
	object->definitionId = NULL;
	if (registration->definitionId && copy_string(object->definitionIdStorage,
		sizeof(object->definitionIdStorage), registration->definitionId))
		object->definitionId = object->definitionIdStorage;
	if (registration->capabilityLevel == PANGEA_SCRIPT_CAPABILITY_DEFAULT)
	{
		object->capabilityLevel = PANGEA_SCRIPT_CAPABILITY_FULL;
	}
	else
	{
		object->capabilityLevel = registration->capabilityLevel;
	}
	memset(object->tags, 0, sizeof(object->tags));
	memset(object->tagStorage, 0, sizeof(object->tagStorage));
	for (int i = 0; i < registration->tagCount; i++)
	{
		if (copy_string(object->tagStorage[i], sizeof(object->tagStorage[i]), registration->tags[i]))
			object->tags[i] = object->tagStorage[i];
	}
	if (object->generation == 0)
		object->generation = 1;
}

static void assign_spawned_object_owner(PangeaScriptObjectHandle handle)
{
	RegisteredObject* child;
	RegisteredObject* owner;
	PangeaScriptObjectHandle ownerHandle = gCurrentCallbackObject;
	bool hasOwnerScope = PangeaScriptBackend_GetCallbackOwner(gBackend, &ownerHandle);

	if (!hasOwnerScope && !gHasCurrentCallbackObject)
		return;

	child = resolve_registered_object(handle);
	owner = resolve_registered_object(ownerHandle);
	if (!child || !owner || child == owner)
		return;

	child->owner = ownerHandle;
	child->hasOwner = true;
}

static void cleanup_owned_children(PangeaScriptObjectHandle ownerHandle)
{
	PangeaScriptObjectHandle children[PANGEA_SCRIPT_MAX_OBJECTS];
	PangeaScriptFrameContext frameContext = {0};
	int childCount = 0;

	if (gHasCurrentCallbackFrame)
		frameContext = gCurrentCallbackFrame;

	for (int i = 0; i < PANGEA_SCRIPT_MAX_OBJECTS; i++)
	{
		RegisteredObject* object = &gRegisteredObjects[i];
		if (!object->active || !object->hasOwner || object->owner.id != ownerHandle.id ||
			object->owner.generation != ownerHandle.generation)
			continue;

		children[childCount++] = (PangeaScriptObjectHandle){
			.id = i + 1,
			.generation = object->generation
		};
	}

	for (int i = 0; i < childCount; i++)
	{
		if (!PangeaScript_ObjectExists(children[i])) continue;
		if (!PangeaScript_DeleteObject(children[i]) && PangeaScript_ObjectExists(children[i]))
			(void)PangeaScript_ApplyObjectLifecycle(children[i], &frameContext, PANGEA_SCRIPT_OBJECT_DESTROY);
	}
}

static void set_error(PangeaScriptStatus status, const char* message)
{
	gLastStatus = status;
	if (status != PANGEA_SCRIPT_OK && status != PANGEA_SCRIPT_FILE_NOT_FOUND)
	{
		gErrorCount++;
		if (status == PANGEA_SCRIPT_BUDGET_EXCEEDED)
		{
			gBudgetExceededCount++;
		}
	}

	if (!message)
		return;
	if (status != PANGEA_SCRIPT_OK && message[0])
		snprintf(gLastRuntimeError, sizeof(gLastRuntimeError), "%s", message);
	if (status == PANGEA_SCRIPT_OK && message[0] == '\0')
	{
		gLastError[0] = '\0';
		return;
	}

	snprintf(gLastError, sizeof(gLastError), "%s", message);
}

static void set_diagnostic_error(PangeaScriptStatus status, const char* message)
{
	set_error(status, message);
}

static void set_backend_error(PangeaScriptStatus status, const char* message)
{
	if (status == PANGEA_SCRIPT_OK)
	{
		if (PangeaScriptBackend_LastHookExecuted(gBackend))
			gConsecutiveHookFailures = 0;
		return;
	}
	gCallbackFailureCount++;
	/* Frame throttling must not disable every object sharing the exhausted quota. */
	if (status == PANGEA_SCRIPT_BUDGET_EXCEEDED && message &&
		strstr(message, "aggregate frame instruction budget"))
	{
		set_diagnostic_error(status, message);
		return;
	}
	gConsecutiveHookFailures++;
	if (gConsecutiveHookFailures >= 5)
	{
		gScriptsDisabled = true;
		PangeaScript_Log(PANGEA_LOG_ERROR, "Native", "Disabling scripting host: exceeded maximum consecutive hook failures (5)");
	}
	if (message && message[0])
		set_error(status, message);
	else if (status == PANGEA_SCRIPT_RUNTIME_ERROR)
		set_error(status, "Lua runtime could not be created; script execution is unavailable");
	else
		set_error(status, "Script execution failed");
}

static PangeaScriptStatus reject_networked_execution(void)
{
	if (!gNetworkedMode)
		return PANGEA_SCRIPT_OK;
	set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Networked scripting is disabled until authority and deterministic synchronization are available");
	return PANGEA_SCRIPT_RUNTIME_ERROR;
}

static const char* command_application_phase(const char* commandId)
{
	if (!commandId)
		return "unknown";
	for (size_t index = 0; index < sizeof(gCommandDescriptors) / sizeof(gCommandDescriptors[0]); index++)
	{
		if (strcmp(gCommandDescriptors[index].id, commandId) == 0)
			return gCommandDescriptors[index].applicationPhase;
	}
	return "unknown";
}

static const char* lifecycle_application_phase(const char* eventId)
{
	if (!eventId)
		return "unknown";
	if (strcmp(eventId, "levelLoad") == 0 || strcmp(eventId, "levelUnload") == 0)
		return "level";
	if (strcmp(eventId, "save") == 0 || strcmp(eventId, "load") == 0)
		return "persistence";
	if (strcmp(eventId, "terrainItem") == 0 || strcmp(eventId, "splineItem") == 0 || strcmp(eventId, "mapItem") == 0)
		return "constructor";
	if (strcmp(eventId, "trigger") == 0 || strcmp(eventId, "pickup") == 0 || strcmp(eventId, "weaponHit") == 0)
		return "interaction";
	if (strcmp(eventId, "damage") == 0 || strcmp(eventId, "damageApplied") == 0)
		return "damage";
	if (strcmp(eventId, "modeTransition") == 0)
		return "mode";
	if (strcmp(eventId, "gameStart") == 0 || strcmp(eventId, "levelStart") == 0 ||
		strcmp(eventId, "levelComplete") == 0 || strcmp(eventId, "gameShutdown") == 0 ||
		strcmp(eventId, "frame") == 0)
		return "callback";
	if (strncmp(eventId, "on", 2) == 0)
		return "callback";
	for (size_t index = 0; index < sizeof(gObjectEventDescriptors) / sizeof(gObjectEventDescriptors[0]); index++)
	{
		if (strcmp(gObjectEventDescriptors[index].id, eventId) == 0)
			return gObjectEventDescriptors[index].applicationPhase;
	}
	return "unknown";
}

static void record_command(const char* commandId, PangeaScriptObjectHandle handle, PangeaScriptStatus status)
{
	PangeaScriptTrace_RecordCommand(commandId, command_application_phase(commandId), handle, status);
}

void PangeaScript_RecordCommand(const char* commandId, PangeaScriptObjectHandle target, PangeaScriptStatus status)
{
	PangeaScript_RecordCommandWithMessage(commandId, target, status, NULL);
}

void PangeaScript_RecordCommandWithMessage(const char* commandId, PangeaScriptObjectHandle target, PangeaScriptStatus status, const char* message)
{
	record_command(commandId, target, status);
	if (status != PANGEA_SCRIPT_OK)
	{
		gCommandRejectionCount++;
		PangeaScriptBackend_RecordCommandFailure(gBackend, commandId, status, message);
	}
}

void PangeaScript_RecordLifecycleEvent(const char* eventId, PangeaScriptObjectHandle target, PangeaScriptStatus status)
{
	PangeaScriptTrace_RecordLifecycle(eventId, lifecycle_application_phase(eventId), target, status);
}

static bool copy_string(char* dest, size_t destSize, const char* source)
{
	if (!dest || destSize == 0 || !source || !source[0])
		return false;

	int written = snprintf(dest, destSize, "%s", source);
	return written >= 0 && (size_t)written < destSize;
}

static char* read_text_file(const char* path, long* outSize)
{
	FILE* file = fopen(path, "rb");
	char rootedPath[PANGEA_SCRIPT_PATH_CAPACITY + 1];
	if (!file && path && path[0] != '/')
	{
		int written = snprintf(rootedPath, sizeof(rootedPath), "/%s", path);
		if (written > 0 && (size_t)written < sizeof(rootedPath))
			file = fopen(rootedPath, "rb");
	}
	if (!file)
		return NULL;

	if (fseek(file, 0, SEEK_END) != 0)
	{
		fclose(file);
		return NULL;
	}

	long size = ftell(file);
	if (size < 0)
	{
		fclose(file);
		return NULL;
	}

	if (fseek(file, 0, SEEK_SET) != 0)
	{
		fclose(file);
		return NULL;
	}

	char* bytes = (char*) malloc((size_t)size + 1);
	if (!bytes)
	{
		fclose(file);
		return NULL;
	}

	size_t readCount = fread(bytes, 1, (size_t)size, file);
	fclose(file);
	if (readCount != (size_t)size)
	{
		free(bytes);
		return NULL;
	}

	bytes[size] = '\0';
	if (outSize)
		*outSize = size;
	return bytes;
}

// Custom JSON parser functions removed. Config parsing is handled in pangea_script_config.c.

PangeaScriptStatus PangeaScript_Init(const PangeaScriptGameInfo* gameInfo)
{
	PangeaScriptFrameContext shutdownFrame = {0};
	PangeaScriptGameInfo effectiveGameInfo;

	if (!gameInfo || !gameInfo->gameId || !gameInfo->gameId[0] || !gameInfo->gameName || !gameInfo->gameName[0])
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "PangeaScript_Init received incomplete game info");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	effectiveGameInfo = *gameInfo;
	PangeaNativeCosts_Reset();
	if (!effectiveGameInfo.loadPersistent)
		effectiveGameInfo.loadPersistent = default_load_persistent;
	if (!effectiveGameInfo.savePersistent)
		effectiveGameInfo.savePersistent = default_save_persistent;

	(void)PangeaScript_ApplyObjectLifecycleToAll(&shutdownFrame, PANGEA_SCRIPT_OBJECT_DESTROY);
	gRulesScriptControlled=false;
	gGameInfo = effectiveGameInfo;
	gNoticeRead = gNoticeWrite = 0;
	gNoticeOverflow=false;
	memset(gObservedRelations,0,sizeof(gObservedRelations));
	gRuntimeFingerprint = compute_runtime_fingerprint(gGameInfo.gameId, NULL, 0);
	if (gBackend)
	{
		PangeaScriptBackend_Destroy(gBackend);
		gBackend = NULL;
	}
	gBackend = PangeaScriptBackend_Create(&effectiveGameInfo);
	if (!gBackend)
	{
		gInitialized = false;
		set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "PangeaScript_Init could not create the scripting backend");
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	}
	gInitialized = true;
	gScriptLoaded = false;
	gActiveScriptPath[0] = '\0';
	gConfigLoaded = false;
	gErrorCount = 0;
	gCommandRejectionCount = 0;
	gCallbackFailureCount = 0;
	gLastError[0] = '\0';
	gLastRuntimeError[0] = '\0';
	gItemRemapCount = 0;
	memset(gNativeItems, 0, sizeof(gNativeItems));
	gNativeItemCount = 0;
	clear_level_settings();
	gBudgetExceededCount = 0;
	gHooksCalledCount = 0;
	gConsecutiveHookFailures = 0;
	gScriptsDisabled = false;
	gNetworkedMode = false;
	gCurrentCallbackFrame = (PangeaScriptFrameContext){0};
	gRulesScriptControlled = false;
	gHasCurrentCallbackFrame = false;
	gLastFrameContext = (PangeaScriptFrameContext){0};
	gHasLastFrameContext = false;
	PangeaScript_ResetCommandTrace();
	PangeaScript_ResetLifecycleTrace();
	reset_objects();
	if (gStartupScriptPath[0])
	{
		PangeaScriptStatus startupStatus = PangeaScript_Reload();
		if (startupStatus != PANGEA_SCRIPT_OK && startupStatus != PANGEA_SCRIPT_FILE_NOT_FOUND)
			set_error(startupStatus, "Configured startup script could not be loaded during initialization");
	}
	set_error(PANGEA_SCRIPT_OK, "");
	return PANGEA_SCRIPT_OK;
}

void PangeaScript_Shutdown(void)
{
	gRulesScriptControlled=false;
	PangeaPresentation_Reset();
	PangeaScriptFrameContext shutdownFrame = {0};
	(void)PangeaScript_ApplyObjectLifecycleToAll(&shutdownFrame, PANGEA_SCRIPT_OBJECT_DESTROY);
	gInitialized = false;
	gRulesScriptControlled=false;
	gScriptLoaded = false;
	gActiveScriptPath[0] = '\0';
	gConfigLoaded = false;
	gItemRemapCount = 0;
	memset(gNativeItems, 0, sizeof(gNativeItems));
	gNativeItemCount = 0;
	clear_level_settings();
	gBudgetExceededCount = 0;
	gHooksCalledCount = 0;
	gConsecutiveHookFailures = 0;
	gScriptsDisabled = false;
	gNetworkedMode = false;
	gCurrentCallbackFrame = (PangeaScriptFrameContext){0};
	gHasCurrentCallbackFrame = false;
	gLastFrameContext = (PangeaScriptFrameContext){0};
	gHasLastFrameContext = false;
	PangeaScript_ResetCommandTrace();
	PangeaScript_ResetLifecycleTrace();
	reset_objects();
	if (gBackend)
	{
		PangeaScriptBackend_Destroy(gBackend);
		gBackend = NULL;
	}
}

bool PangeaScript_IsEnabled(void)
{
	return gInitialized;
}

bool PangeaScript_HasRunnableModule(void)
{
	return gScriptLoaded && gBackend != NULL && !gNetworkedMode;
}

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
void PangeaScript_SetNetworkedMode(bool networked)
{
	gNetworkedMode = networked;
}

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
bool PangeaScript_IsNetworkedMode(void)
{
	return gNetworkedMode;
}

PangeaScriptStatus PangeaScript_SetStartupScript(const char* path)
{
	if (!path || !path[0])
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Startup script path is empty");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (!is_safe_script_path(path))
	{
		set_error(PANGEA_SCRIPT_CONFIG_ERROR, "Invalid script path: must be relative and cannot contain traversal");
		return PANGEA_SCRIPT_CONFIG_ERROR;
	}
	if (!copy_string(gStartupScriptPath, sizeof(gStartupScriptPath), path))
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Startup script path is empty");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (!gInitialized)
		return PANGEA_SCRIPT_OK;

	return PangeaScript_Reload();
}

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
PangeaScriptStatus PangeaScript_SetConfigPath(const char* path)
{
	if (!copy_string(gConfigPath, sizeof(gConfigPath), path))
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Config path is empty");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}

	return PANGEA_SCRIPT_OK;
}

#include "pangea_script_prepared.inc"

PangeaScriptStatus PangeaScript_Reload(void)
{
	if (!gInitialized)
	{
		set_error(PANGEA_SCRIPT_NOT_ENABLED, "Scripting host is not initialized");
		return PANGEA_SCRIPT_NOT_ENABLED;
	}

	const char* scriptPath = gStartupScriptPath[0] ? gStartupScriptPath : "Data/Scripts/dist/main.lua";
	long scriptSize = 0;
	char* script = read_text_file(scriptPath, &scriptSize);
	if (!script)
	{
		set_diagnostic_error(PANGEA_SCRIPT_FILE_NOT_FOUND, "Script file not found");
		return PANGEA_SCRIPT_FILE_NOT_FOUND;
	}

	if (scriptSize<=0)
	{
		free(script);
		set_diagnostic_error(PANGEA_SCRIPT_PARSE_ERROR, "Script file is empty");
		return PANGEA_SCRIPT_PARSE_ERROR;
	}
	const uint32_t candidateFingerprint=compute_runtime_fingerprint(gGameInfo.gameId,(const unsigned char*)script,(size_t)scriptSize);

	if (gBackend)
	{
		char backendError[PANGEA_SCRIPT_ERROR_CAPACITY];
		backendError[0] = '\0';
		PangeaScriptBackend* candidate = NULL;
		PangeaScriptStatus status = PangeaScriptBackend_Stage(gBackend, script, &candidate, backendError, sizeof(backendError));
		free(script);
		if (status != PANGEA_SCRIPT_OK)
		{
			set_diagnostic_error(status, backendError[0] ? backendError : "Script execution failed");
			return status;
		}
		if (gScriptLoaded)
		{
			const PangeaScriptFrameContext resetFrame = gHasCurrentCallbackFrame
				? gCurrentCallbackFrame
				: (gHasLastFrameContext ? gLastFrameContext : (PangeaScriptFrameContext){0});
			reset_level_config_objects(&resetFrame);
			reset_scripted_objects();
		}
		PangeaScriptBackend* previous = gBackend;
		gBackend = candidate;
		PangeaScriptBackend_Activate(gBackend, previous);
		PangeaScriptBackend_Destroy(previous);

		gScriptLoaded=true;
		copy_string(gActiveScriptPath, sizeof(gActiveScriptPath), scriptPath);
		gRuntimeFingerprint=candidateFingerprint;
		gHooksCalledCount = 0;
		gConsecutiveHookFailures = 0;
		gScriptsDisabled = false;
		gLastError[0] = '\0';
		gLastRuntimeError[0] = '\0';
		set_error(PANGEA_SCRIPT_OK, "");
		return PANGEA_SCRIPT_OK;
	}

	free(script);
	set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Lua runtime is not linked; script execution is unavailable");
	return PANGEA_SCRIPT_RUNTIME_ERROR;
}

static bool ensure_startup_script_loaded(void)
{
	if (gScriptLoaded || !gInitialized || !gStartupScriptPath[0])
		return gScriptLoaded;
	return PangeaScript_Reload() == PANGEA_SCRIPT_OK;
}

const char* PangeaScript_GetLastError(void)
{
	return gLastError;
}

void PangeaScript_ClearLastError(void)
{
	gLastStatus = PANGEA_SCRIPT_OK;
	gLastError[0] = '\0';
	gLastRuntimeError[0] = '\0';
}

int PangeaScript_GetErrorCount(void)
{
	return gErrorCount;
}

PangeaScriptStatus PangeaScript_GetLastStatus(void)
{
	return gLastStatus;
}

static void reset_level_config_objects(const PangeaScriptFrameContext* frame)
{
	const bool previousRetiring = gRetiringRuntime;
	gRetiringRuntime = true;
	PangeaScriptObjectHandle handles[PANGEA_SCRIPT_MAX_OBJECTS];
	int count = PangeaScript_GetRegisteredObjectCount();
	for (int i = 0; i < count; i++)
		(void) PangeaScript_GetRegisteredObjectHandle(i, &handles[i]);
	for (int i = 0; i < count; i++)
	{
		RegisteredObject* object = resolve_registered_object(handles[i]);
		if (!object) continue;
		if (object->scriptCreated || object->ops == &kScriptedOps || (object->definitionId && object->definitionId[0]))
		{
			if (!PangeaScript_DeleteObject(handles[i]) && resolve_registered_object(handles[i]))
				(void) PangeaScript_UnregisterObject(handles[i]);
			continue;
		}
		if (object->controlToken) (void) PangeaScript_ReleaseObjectControl(handles[i], object->controlToken);
		(void) PangeaScript_CallObjectEvent(handles[i], frame, "destroy");
		object = resolve_registered_object(handles[i]);
		if (!object) continue;
		cleanup_owned_children(handles[i]);
		object = resolve_registered_object(handles[i]);
		if (object)
		{
			object->attached = false;
			object->attachmentParent = (PangeaScriptObjectHandle){0};
			object->attachmentOriginalControl = false;
			object->scriptControlled = false;
		}
	}
	gRetiringRuntime = previousRetiring;
}

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
PangeaScriptStatus PangeaScript_LoadLevelConfig(int levelNum)
{
	long configSize = 0;
	char* config = read_text_file(gConfigPath, &configSize);
	if (!config)
	{
		set_diagnostic_error(PANGEA_SCRIPT_FILE_NOT_FOUND, "Script config file not found");
		return PANGEA_SCRIPT_FILE_NOT_FOUND;
	}

	if (configSize > PANGEA_SCRIPT_CONFIG_CAPACITY)
	{
		free(config);
		set_diagnostic_error(PANGEA_SCRIPT_CONFIG_ERROR, "Script config file is too large");
		return PANGEA_SCRIPT_CONFIG_ERROR;
	}

	char errorMsg[512];
	errorMsg[0] = '\0';

	PangeaConfig* parsedConfig = (PangeaConfig*)calloc(1, sizeof(*parsedConfig));
	if (!parsedConfig)
	{
		free(config);
		set_diagnostic_error(PANGEA_SCRIPT_CONFIG_ERROR, "Could not allocate level configuration");
		return PANGEA_SCRIPT_CONFIG_ERROR;
	}
	PangeaScriptStatus parseStatus = PangeaScript_ParseConfig(config, levelNum, parsedConfig, errorMsg, sizeof(errorMsg));
	if (parseStatus != PANGEA_SCRIPT_OK)
	{
		free(parsedConfig);
		free(config);
		set_diagnostic_error(parseStatus, errorMsg);
		return parseStatus;
	}

	bool found = parsedConfig->level.hasConfig;
	const char* scriptPath = parsedConfig->level.scriptPath;
	if (found && scriptPath[0] && !is_script_data_path(scriptPath))
	{
		free(parsedConfig);
		free(config);
		set_diagnostic_error(PANGEA_SCRIPT_CONFIG_ERROR, "Invalid script path: path traversal detected");
		return PANGEA_SCRIPT_CONFIG_ERROR;
	}
	PangeaScriptBackend* candidate = NULL;
	uint32_t candidateFingerprint = 0;
	if (found && scriptPath[0])
	{
		long scriptSize = 0;
		char* script = read_text_file(scriptPath, &scriptSize);
		if (!script || scriptSize <= 0)
		{
			PangeaScriptStatus status = script ? PANGEA_SCRIPT_PARSE_ERROR : PANGEA_SCRIPT_FILE_NOT_FOUND;
			free(script);
			free(parsedConfig);
			free(config);
			set_diagnostic_error(status, status == PANGEA_SCRIPT_FILE_NOT_FOUND ? "Configured script file not found" : "Configured script file is empty");
			return status;
		}
		candidateFingerprint = compute_runtime_fingerprint(gGameInfo.gameId, (const unsigned char*)script, (size_t)scriptSize);
		char backendError[PANGEA_SCRIPT_ERROR_CAPACITY] = {0};
		gStagingConfig = parsedConfig;
		PangeaScriptStatus status = PangeaScriptBackend_Stage(gBackend, script, &candidate, backendError, sizeof(backendError));
		gStagingConfig = NULL;
		free(script);
		if (status != PANGEA_SCRIPT_OK)
		{
			free(parsedConfig);
			free(config);
			set_diagnostic_error(status, backendError[0] ? backendError : "Could not stage the configured script");
			return status;
		}
	}

	PangeaScriptFrameContext resetFrame = {
		.levelNum = levelNum,
		.frameNum = 0,
		.deltaSeconds = 0.0f,
		.levelTimeSeconds = 0.0f,
	};
	reset_level_config_objects(&resetFrame);
	gItemRemapCount = 0;
	clear_level_settings();
	gParsedConfig = *parsedConfig;
	free(parsedConfig);
	scriptPath = gParsedConfig.level.scriptPath;

	if (found)
	{
		gItemRemapCount = gParsedConfig.level.itemRemapCount;
		for (int i = 0; i < gItemRemapCount; i++)
		{
			gItemRemaps[i] = gParsedConfig.level.itemRemaps[i];
		}

		gLevelSettingCount = gParsedConfig.level.levelSettingCount;
		for (int i = 0; i < gLevelSettingCount; i++)
		{
			gLevelSettings[i] = gParsedConfig.level.levelSettings[i];
		}

		gLevelAssetDependencyCount = gParsedConfig.level.assetDependencyCount;
		for (int i = 0; i < gLevelAssetDependencyCount; i++)
		{
			gLevelAssetDependencies[i] = gParsedConfig.level.assetDependencies[i];
		}

		gCustomObjectCount = gParsedConfig.level.customObjectCount;
		for (int i = 0; i < gCustomObjectCount; i++)
		{
			gCustomObjects[i] = gParsedConfig.level.customObjects[i];
		}
		gTerrainReplacementCount = gParsedConfig.level.terrainReplacementCount;
		for (int i = 0; i < gTerrainReplacementCount; i++)
			gTerrainReplacements[i] = gParsedConfig.level.terrainReplacements[i];
		gMapReplacementCount = gParsedConfig.level.mapReplacementCount;
		for (int i = 0; i < gMapReplacementCount; i++)
			gMapReplacements[i] = gParsedConfig.level.mapReplacements[i];
		gSplineReplacementCount = gParsedConfig.level.splineReplacementCount;
		for (int i = 0; i < gSplineReplacementCount; i++)
			gSplineReplacements[i] = gParsedConfig.level.splineReplacements[i];
	}

	if (candidate)
	{
		copy_string(gStartupScriptPath, sizeof(gStartupScriptPath), scriptPath);
		copy_string(gActiveScriptPath, sizeof(gActiveScriptPath), scriptPath);
		PangeaScriptBackend* previous = gBackend;
		gBackend = candidate;
		PangeaScriptBackend_Activate(gBackend, previous);
		PangeaScriptBackend_Destroy(previous);
		gScriptLoaded = true;
		gNoticeRead=gNoticeWrite=0;
		gNoticeOverflow=false;
		gRuntimeFingerprint = candidateFingerprint;
		gHooksCalledCount = 0;
		gConsecutiveHookFailures = 0;
		gScriptsDisabled = false;
		gLastRuntimeError[0] = '\0';
	}

	free(config);
	gConfigLoaded = true;
	set_error(PANGEA_SCRIPT_OK, "");
	return PANGEA_SCRIPT_OK;
}

int PangeaScript_RemapTerrainItemType(int levelNum, int itemType)
{
	const ItemRemap* remaps = gStagingConfig ? gStagingConfig->level.itemRemaps : gItemRemaps;
	int count = gStagingConfig ? gStagingConfig->level.itemRemapCount : gItemRemapCount;
	for (int i = 0; i < count; i++)
	{
		if (remaps[i].levelNum == levelNum && remaps[i].fromType == itemType)
			return remaps[i].toType;
	}
	return itemType;
}

int PangeaScript_GetLevelAssetDependencyCount(void)
{
	return gStagingConfig ? gStagingConfig->level.assetDependencyCount : gLevelAssetDependencyCount;
}

bool PangeaScript_GetLevelAssetDependency(int index, PangeaScriptAssetDependency* outDependency)
{
	if (!outDependency || index < 0 || index >= PangeaScript_GetLevelAssetDependencyCount())
		return false;

	*outDependency = gStagingConfig ? gStagingConfig->level.assetDependencies[index] : gLevelAssetDependencies[index];
	return true;
}

int PangeaScript_GetCustomObjectDefinitionCount(void)
{
	return gStagingConfig ? gStagingConfig->level.customObjectCount : gCustomObjectCount;
}

const PangeaScriptCustomObjectDefinition* PangeaScript_GetCustomObjectDefinition(const char* id)
{
	if (!id || !id[0])
		return NULL;

	const PangeaScriptCustomObjectDefinition* definitions = gStagingConfig ? gStagingConfig->level.customObjects : gCustomObjects;
	for (int i = 0; i < PangeaScript_GetCustomObjectDefinitionCount(); i++)
	{
		if (strcmp(definitions[i].id, id) == 0)
			return &definitions[i];
	}
	return NULL;
}

const PangeaScriptTerrainReplacement* PangeaScript_GetTerrainReplacement(int itemIndex, int nativeType, float x, float z)
{
	for (int i = 0; i < gTerrainReplacementCount; i++)
	{
		const PangeaScriptTerrainReplacement* replacement = &gTerrainReplacements[i];
		float dx = replacement->x - x;
		float dz = replacement->z - z;
		if (replacement->itemIndex == itemIndex && replacement->nativeType == nativeType &&
			dx > -0.5f && dx < 0.5f && dz > -0.5f && dz < 0.5f)
			return replacement;
	}
	return NULL;
}

const PangeaScriptMapReplacement* PangeaScript_GetMapReplacement(int itemIndex, int nativeType, float x, float y)
{
	for (int i = 0; i < gMapReplacementCount; i++)
	{
		const PangeaScriptMapReplacement* replacement = &gMapReplacements[i];
		float dx = replacement->x - x;
		float dy = replacement->y - y;
		if (replacement->itemIndex == itemIndex && replacement->nativeType == nativeType &&
			dx > -0.5f && dx < 0.5f && dy > -0.5f && dy < 0.5f)
			return replacement;
	}
	return NULL;
}

const PangeaScriptSplineReplacement* PangeaScript_GetSplineReplacement(int splineNum, int itemIndex, int nativeType, float placement)
{
	for (int i = 0; i < gSplineReplacementCount; i++)
	{
		const PangeaScriptSplineReplacement* replacement = &gSplineReplacements[i];
		float delta = replacement->placement - placement;
		if (replacement->splineNum == splineNum && replacement->itemIndex == itemIndex &&
			replacement->nativeType == nativeType && delta > -0.0001f && delta < 0.0001f)
			return replacement;
	}
	return NULL;
}

bool PangeaScript_GetLevelFloatSetting(const char* key, float* outValue)
{
	const LevelSetting* setting = find_level_setting(key);
	if (!setting || !outValue)
		return false;

	if (setting->type == LEVEL_SETTING_FLOAT)
	{
		*outValue = setting->floatValue;
		return true;
	}

	if (setting->type == LEVEL_SETTING_INT)
	{
		*outValue = (float)setting->intValue;
		return true;
	}

	return false;
}

bool PangeaScript_GetLevelIntSetting(const char* key, int* outValue)
{
	const LevelSetting* setting = find_level_setting(key);
	if (!setting || !outValue || setting->type != LEVEL_SETTING_INT)
		return false;

	*outValue = setting->intValue;
	return true;
}

bool PangeaScript_GetLevelBoolSetting(const char* key, bool* outValue)
{
	const LevelSetting* setting = find_level_setting(key);
	if (!setting || !outValue || setting->type != LEVEL_SETTING_BOOL)
		return false;

	*outValue = setting->boolValue;
	return true;
}

bool PangeaScript_GetLevelStringSetting(const char* key, char* outValue, int capacity)
{
	const LevelSetting* setting = find_level_setting(key);
	if (!setting || !outValue || capacity <= 0 || setting->type != LEVEL_SETTING_STRING)
		return false;

	snprintf(outValue, (size_t)capacity, "%s", setting->stringValue);
	return true;
}

static const char* lifecycle_event_for_hook(PangeaScriptHook hook)
{
	switch (hook)
	{
		case PANGEA_SCRIPT_HOOK_GAME_START: return "gameStart";
		case PANGEA_SCRIPT_HOOK_LEVEL_LOAD: return "levelLoad";
		case PANGEA_SCRIPT_HOOK_LEVEL_START: return "levelStart";
		case PANGEA_SCRIPT_HOOK_FRAME: return "frame";
		case PANGEA_SCRIPT_HOOK_LEVEL_COMPLETE: return "levelComplete";
		case PANGEA_SCRIPT_HOOK_LEVEL_UNLOAD: return "levelUnload";
		case PANGEA_SCRIPT_HOOK_GAME_SHUTDOWN: return "gameShutdown";
		case PANGEA_SCRIPT_HOOK_SAVE: return "save";
		case PANGEA_SCRIPT_HOOK_LOAD: return "load";
		default: return NULL;
	}
}

PangeaScriptStatus PangeaScript_CallLevelHook(PangeaScriptHook hook, const PangeaScriptLevelContext* context)
{
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	const char* lifecycleEvent = lifecycle_event_for_hook(hook);

	if (!gInitialized)
	{
		set_error(PANGEA_SCRIPT_NOT_ENABLED, "Scripting host is not initialized");
		return PANGEA_SCRIPT_NOT_ENABLED;
	}
	if (hook == PANGEA_SCRIPT_HOOK_LEVEL_LOAD)
	{
		PangeaPresentation_Reset();
		gRulesScriptControlled=false;
	}
	status = reject_networked_execution();
	if (status != PANGEA_SCRIPT_OK)
		goto level_cleanup;
	if (gScriptsDisabled)
	{
		if (!gLastError[0])
			set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Scripting is disabled after repeated runtime failures");
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
		goto level_cleanup;
	}
	gHooksCalledCount++;
	if (!gScriptLoaded && !ensure_startup_script_loaded())
	{
		if (!gLastError[0])
			set_error(PANGEA_SCRIPT_FILE_NOT_FOUND, "No startup script is loaded");
		status = PANGEA_SCRIPT_FILE_NOT_FOUND;
		goto level_cleanup;
	}
	if (!gBackend)
	{
		set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Scripting backend is unavailable");
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
		goto level_cleanup;
	}

	char backendError[PANGEA_SCRIPT_ERROR_CAPACITY];
	backendError[0] = '\0';
	const bool previousFrameValid = gHasCurrentCallbackFrame;
	const PangeaScriptFrameContext previousFrame = gCurrentCallbackFrame;
	if (context)
	{
		gCurrentCallbackFrame.levelNum = context->levelNum;
		gCurrentCallbackFrame.frameNum = 0;
		gCurrentCallbackFrame.deltaSeconds = 0.0f;
		gCurrentCallbackFrame.levelTimeSeconds = 0.0f;
		gHasCurrentCallbackFrame = true;
	}
	status = PangeaScriptBackend_CallLevelHook(gBackend, hook, context, backendError, (int)sizeof(backendError));
	gCurrentCallbackFrame = previousFrame;
	gHasCurrentCallbackFrame = previousFrameValid;
	set_backend_error(status, backendError);

	level_cleanup:
	if (hook == PANGEA_SCRIPT_HOOK_LEVEL_UNLOAD)
	{
		PangeaScriptFrameContext lifecycleContext = {
			.levelNum = context ? context->levelNum : 0,
		};
		if (gScriptLoaded && gBackend && !gScriptsDisabled && !gNetworkedMode)
		{
			PangeaScriptStatus cleanupStatus = PangeaScript_ApplyObjectLifecycleToAll(&lifecycleContext, PANGEA_SCRIPT_OBJECT_DESTROY);
			if (status == PANGEA_SCRIPT_OK && cleanupStatus != PANGEA_SCRIPT_OK)
				status = cleanupStatus;
		}
		reset_objects();
		PangeaPresentation_Reset();
	}
	if (lifecycleEvent)
		PangeaScript_RecordLifecycleEvent(lifecycleEvent, (PangeaScriptObjectHandle){0}, status);
	return status;
}

PangeaScriptStatus PangeaScript_CallNativeSaveHook(int levelNum, int saveSlot, bool loading)
{
	char slotName[32];
	PangeaScriptLevelContext context = {0};
	snprintf(slotName, sizeof(slotName), "slot-%d", saveSlot);
	context.levelNum = levelNum;
	context.levelName = slotName;
	return PangeaScript_CallLevelHook(loading ? PANGEA_SCRIPT_HOOK_LOAD : PANGEA_SCRIPT_HOOK_SAVE, &context);
}

PangeaScriptStatus PangeaScript_CallFrameHook(const PangeaScriptFrameContext* context)
{
	if (context) PangeaNativeCosts_Frame(context->levelNum, context->frameNum);
	emit_native_inspector(context);
	if (!gInitialized)
	{
		set_error(PANGEA_SCRIPT_NOT_ENABLED, "Scripting host is not initialized");
		return PANGEA_SCRIPT_NOT_ENABLED;
	}
	if (!context)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Frame hook context is required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (reject_networked_execution() != PANGEA_SCRIPT_OK)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	if (gScriptsDisabled)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	if (gNoticeOverflow)
	{
		gScriptsDisabled=true;
		set_diagnostic_error(PANGEA_SCRIPT_BUDGET_EXCEEDED,"Native lifecycle notice capacity exceeded; reload scripts before continuing");
		return PANGEA_SCRIPT_BUDGET_EXCEEDED;
	}
	gHooksCalledCount++;
	if (!gScriptLoaded && !ensure_startup_script_loaded())
		return PANGEA_SCRIPT_FILE_NOT_FOUND;
	if (!gBackend)
		return PANGEA_SCRIPT_RUNTIME_ERROR;

	char backendError[PANGEA_SCRIPT_ERROR_CAPACITY];
	backendError[0] = '\0';
	const bool previousFrameValid = gHasCurrentCallbackFrame;
	const PangeaScriptFrameContext previousFrame = gCurrentCallbackFrame;
	if (gHasLastFrameContext)
	{
		const char* previousMode = gLastFrameContext.mode;
		const char* currentMode = context->mode;
		const bool modeChanged = (previousMode == NULL) != (currentMode == NULL) ||
			(previousMode && currentMode && strcmp(previousMode, currentMode) != 0);
		const bool modeStateChanged = gLastFrameContext.hasModeState != context->hasModeState ||
			(context->hasModeState && (gLastFrameContext.modePhase != context->modePhase ||
			gLastFrameContext.modeWave != context->modeWave ||
			gLastFrameContext.modeTimer != context->modeTimer));
		if (modeChanged || modeStateChanged)
			PangeaScript_RecordLifecycleEvent("modeTransition", (PangeaScriptObjectHandle){0}, PANGEA_SCRIPT_OK);
	}
	if (context)
	{
		gCurrentCallbackFrame = *context;
		gLastFrameContext = *context;
		gHasLastFrameContext = true;
		gHasCurrentCallbackFrame = true;
	}
	for (int i = 0; i < PANGEA_SCRIPT_MAX_OBJECTS; i++)
		if (gRegisteredObjects[i].active)
		{
			RegisteredObject* object = &gRegisteredObjects[i];
			if (object->kinematicVelocity && object->ops && object->ops->setVelocity)
			{
				const PangeaScriptVector3 stopped = {0};
				(void)object->ops->setVelocity(object->nativeObject, &stopped);
				object->kinematicVelocity = false;
				object->kinematicDelta = (PangeaScriptVector3){0};
			}
			observe_object_death((PangeaScriptObjectHandle){i + 1, gRegisteredObjects[i].generation}, &gRegisteredObjects[i]);
		}
	observe_player_relations();
	PangeaScriptStatus status = PangeaScriptBackend_CallFrameHook(gBackend, context, backendError, (int)sizeof(backendError));
	gCurrentCallbackFrame = previousFrame;
	gHasCurrentCallbackFrame = previousFrameValid;
	set_backend_error(status, backendError);
	return status;
}

PangeaScriptStatus PangeaScript_CallTerrainItemHook(PangeaScriptTerrainItemContext* context)
{
	if (!context)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Terrain item hook context is required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (!gInitialized)
		return PANGEA_SCRIPT_NOT_ENABLED;
	if (!gGameInfo.capabilities.terrainItems)
	{
		set_error(PANGEA_SCRIPT_INCOMPATIBLE_ITEM, "Terrain item scripting is unavailable for this game");
		return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	}
	if (reject_networked_execution() != PANGEA_SCRIPT_OK)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	if (gScriptsDisabled)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	gHooksCalledCount++;
	if (!gScriptLoaded && !ensure_startup_script_loaded())
		return PANGEA_SCRIPT_FILE_NOT_FOUND;
	if (!gBackend)
		return PANGEA_SCRIPT_RUNTIME_ERROR;

	char backendError[PANGEA_SCRIPT_ERROR_CAPACITY];
	backendError[0] = '\0';
	PangeaScriptStatus status = PangeaScriptBackend_CallTerrainItemHook(gBackend, context, backendError, (int)sizeof(backendError));
	set_backend_error(status, backendError);
	PangeaScript_RecordLifecycleEvent("terrainItem", (PangeaScriptObjectHandle){0}, status);
	return status;
}

PangeaScriptStatus PangeaScript_CallSplineItemHook(PangeaScriptSplineItemContext* context)
{
	if (!context)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Spline item hook context is required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (!gInitialized)
		return PANGEA_SCRIPT_NOT_ENABLED;
	if (!gGameInfo.capabilities.splineItems)
	{
		set_error(PANGEA_SCRIPT_INCOMPATIBLE_ITEM, "Spline item scripting is unavailable for this game");
		return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	}
	if (reject_networked_execution() != PANGEA_SCRIPT_OK)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	if (gScriptsDisabled)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	gHooksCalledCount++;
	if (!gScriptLoaded && !ensure_startup_script_loaded())
		return PANGEA_SCRIPT_FILE_NOT_FOUND;
	if (!gBackend)
		return PANGEA_SCRIPT_RUNTIME_ERROR;

	char backendError[PANGEA_SCRIPT_ERROR_CAPACITY];
	backendError[0] = '\0';
	PangeaScriptStatus status = PangeaScriptBackend_CallSplineItemHook(gBackend, context, backendError, (int)sizeof(backendError));
	set_backend_error(status, backendError);
	PangeaScript_RecordLifecycleEvent("splineItem", (PangeaScriptObjectHandle){0}, status);
	return status;
}

PangeaScriptStatus PangeaScript_CallMapItemHook(PangeaScriptMapItemContext* context)
{
	if (!context)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Map item hook context is required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (!gInitialized)
		return PANGEA_SCRIPT_NOT_ENABLED;
	if (!gGameInfo.capabilities.mapItems)
	{
		set_error(PANGEA_SCRIPT_INCOMPATIBLE_ITEM, "Map item scripting is unavailable for this game");
		return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	}
	if (reject_networked_execution() != PANGEA_SCRIPT_OK)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	if (gScriptsDisabled)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	gHooksCalledCount++;
	if (!gScriptLoaded && !ensure_startup_script_loaded())
		return PANGEA_SCRIPT_FILE_NOT_FOUND;
	if (!gBackend)
		return PANGEA_SCRIPT_RUNTIME_ERROR;

	char backendError[PANGEA_SCRIPT_ERROR_CAPACITY];
	backendError[0] = '\0';
	PangeaScriptStatus status = PangeaScriptBackend_CallMapItemHook(gBackend, context, backendError, (int)sizeof(backendError));
	set_backend_error(status, backendError);
	PangeaScript_RecordLifecycleEvent("mapItem", (PangeaScriptObjectHandle){0}, status);
	return status;
}

static PangeaScriptStatus call_object_event(PangeaScriptObjectHandle handle, const PangeaScriptFrameContext* frameContext, const char* event, bool hasEventValue, int eventValue, PangeaScriptObjectHandle other, bool hasOther, unsigned int sideBits, PangeaScriptObjectFrameResult* outResult)
{
	if (!frameContext || !outResult || !is_supported_object_event(event))
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "PangeaScript_CallObjectEvent received an incomplete context, result, or unsupported event");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}

	outResult->hasPositionOffset = false;
	outResult->positionOffset.x = 0.0f;
	outResult->positionOffset.y = 0.0f;
	outResult->positionOffset.z = 0.0f;

	if (!gInitialized)
		return PANGEA_SCRIPT_NOT_ENABLED;
	if (reject_networked_execution() != PANGEA_SCRIPT_OK)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	if (gScriptsDisabled)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	gHooksCalledCount++;
	if (!gScriptLoaded && !ensure_startup_script_loaded())
		return PANGEA_SCRIPT_FILE_NOT_FOUND;
	if (!gBackend)
		return PANGEA_SCRIPT_RUNTIME_ERROR;

	RegisteredObject* object = resolve_registered_object(handle);
	if (!object)
	{
		char message[160];
		snprintf(message, sizeof(message), "Object event %s received an unknown or stale object handle %d:%u", event, handle.id, handle.generation);
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, message);
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (!object->enabled && strcmp(event, "activate") != 0 && strcmp(event, "streamIn") != 0 &&
		strcmp(event, "deactivate") != 0 && strcmp(event, "streamOut") != 0 &&
		strcmp(event, "checkpointReset") != 0 && strcmp(event, "destroy") != 0)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "PangeaScript_CallObjectEvent received a deactivated object handle");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}

	if (!object->ops || !object->ops->getPosition)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "PangeaScript_CallObjectEvent received an object without position access");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}

	PangeaScriptVector3 position = {0};
	if (!object->ops->getPosition(object->nativeObject, &position) &&
		!object_event_allows_position_fallback(event))
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "PangeaScript_CallObjectEvent could not read the object's current position");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}

	const PangeaScriptObjectFrameContext context =
	{
		.levelNum = frameContext->levelNum,
		.frameNum = frameContext->frameNum,
		.deltaSeconds = frameContext->deltaSeconds,
		.levelTimeSeconds = frameContext->levelTimeSeconds,
		.object = handle,
		.position = position,
		.objectType = object->objectType,
		.definitionId = object->definitionId,
		.tags = object->tags,
		.tagCount = object->tagCount,
		.event = event,
		.hasEventValue = hasEventValue,
		.eventValue = eventValue,
		.other = other,
		.hasOther = hasOther,
		.sideBits = sideBits,
	};

	char backendError[PANGEA_SCRIPT_ERROR_CAPACITY];
	backendError[0] = '\0';
	const bool destroying = strcmp(event, "destroy") == 0;
	const bool previousFrameValid = gHasCurrentCallbackFrame;
	const PangeaScriptFrameContext previousFrame = gCurrentCallbackFrame;
	const bool previousObjectValid = gHasCurrentCallbackObject;
	const PangeaScriptObjectHandle previousObject = gCurrentCallbackObject;
	PangeaScriptObjectFrameResult* const previousObjectFrameResult = gCurrentObjectFrameResult;
	const bool previousDestroying = object->destroying;
	gCurrentCallbackFrame = *frameContext;
	gHasCurrentCallbackFrame = true;
	gCurrentCallbackObject = handle;
	gHasCurrentCallbackObject = true;
	const bool updating = strcmp(event, "update") == 0;
	gCurrentObjectFrameResult = updating ? outResult : NULL;
	if (destroying)
		object->destroying = true;
	PangeaScriptStatus status = PangeaScriptBackend_CallObjectFrameHook(gBackend, &context, outResult, backendError, (int)sizeof(backendError));
	if (!updating || status != PANGEA_SCRIPT_OK)
		PangeaScript_RecordLifecycleEvent(event, handle, status);
	if (resolve_registered_object(handle) == object)
		object->destroying = previousDestroying;
	gCurrentCallbackFrame = previousFrame;
	gHasCurrentCallbackFrame = previousFrameValid;
	gCurrentCallbackObject = previousObject;
	gHasCurrentCallbackObject = previousObjectValid;
	gCurrentObjectFrameResult = previousObjectFrameResult;
	set_backend_error(status, backendError);
	return status;
}

PangeaScriptStatus PangeaScript_CallObjectFrame(PangeaScriptObjectHandle handle, const PangeaScriptFrameContext* frameContext, PangeaScriptObjectFrameResult* outResult)
{
	PangeaScriptStatus status = call_object_event(handle, frameContext, "update", false, 0, (PangeaScriptObjectHandle){0}, false, 0, outResult);
	RegisteredObject* object = resolve_registered_object(handle);
	if (status == PANGEA_SCRIPT_OK && object && object->ops == &kScriptedOps)
		ScriptedAdvance((ScriptedObjectState*)object->nativeObject, frameContext ? frameContext->deltaSeconds : 0.0f);
	return status;
}

PangeaScriptStatus PangeaScript_CallObjectEvent(PangeaScriptObjectHandle handle, const PangeaScriptFrameContext* frameContext, const char* event)
{
	PangeaScriptObjectFrameResult ignoredResult;
	if (!event || !event[0])
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Object event name is required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	return call_object_event(handle, frameContext, event, false, 0, (PangeaScriptObjectHandle){0}, false, 0, &ignoredResult);
}

PangeaScriptStatus PangeaScript_CallObjectEventWithValue(PangeaScriptObjectHandle handle, const PangeaScriptFrameContext* frameContext, const char* event, int eventValue)
{
	PangeaScriptObjectFrameResult ignoredResult;
	if (!event || !event[0])
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Object event name is required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	return call_object_event(handle, frameContext, event, true, eventValue, (PangeaScriptObjectHandle){0}, false, 0, &ignoredResult);
}

static const char* lifecycle_event_name(PangeaScriptObjectLifecycle lifecycle)
{
	switch (lifecycle)
	{
		case PANGEA_SCRIPT_OBJECT_ACTIVATE: return "activate";
		case PANGEA_SCRIPT_OBJECT_DEACTIVATE: return "deactivate";
		case PANGEA_SCRIPT_OBJECT_STREAM_IN: return "streamIn";
		case PANGEA_SCRIPT_OBJECT_STREAM_OUT: return "streamOut";
		case PANGEA_SCRIPT_OBJECT_CHECKPOINT_RESET: return "checkpointReset";
		case PANGEA_SCRIPT_OBJECT_DESTROY: return "destroy";
		default: return NULL;
	}
}

PangeaScriptStatus PangeaScript_ApplyObjectLifecycle(PangeaScriptObjectHandle handle, const PangeaScriptFrameContext* frameContext, PangeaScriptObjectLifecycle lifecycle)
{
	const char* event = lifecycle_event_name(lifecycle);
	if (!event || !frameContext)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Object lifecycle transition is incomplete");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	RegisteredObject* transitioning=resolve_registered_object(handle);
	if (transitioning && lifecycle==PANGEA_SCRIPT_OBJECT_STREAM_OUT && !transitioning->removalReason) transitioning->removalReason="streamed-out";

	if (lifecycle == PANGEA_SCRIPT_OBJECT_CHECKPOINT_RESET && gBackend)
	{
		PangeaScriptBackend_ClearResourceGroups(gBackend, handle, "checkpoint-reset");
		for (int i = 0; i < PANGEA_SCRIPT_MAX_OBJECTS; i++)
		{
			RegisteredObject* leased = &gRegisteredObjects[i];
			if (leased->active && leased->controlToken &&
				((leased->controlOwner.id == handle.id && leased->controlOwner.generation == handle.generation) || (i + 1 == handle.id && leased->generation == handle.generation)))
				(void) PangeaScript_ReleaseObjectControl((PangeaScriptObjectHandle){i + 1, leased->generation}, leased->controlToken);
		}
		/* Capture the first checkpoint baseline, then restore it on later resets. */
		if (!PangeaScriptBackend_RestoreObjectCheckpointState(gBackend, handle))
			PangeaScriptBackend_CaptureObjectCheckpointState(gBackend, handle);
		/* Reset callbacks may create work for the restored encounter. */
		PangeaScriptBackend_ClearObjectResources(gBackend, handle);
	}

	PangeaScriptStatus status = PangeaScript_CallObjectEvent(handle, frameContext, event);
	RegisteredObject* object = resolve_registered_object(handle);
	const bool destructive = lifecycle == PANGEA_SCRIPT_OBJECT_STREAM_OUT || lifecycle == PANGEA_SCRIPT_OBJECT_DESTROY;
	if (status != PANGEA_SCRIPT_OK && !destructive)
	{
		if (lifecycle == PANGEA_SCRIPT_OBJECT_STREAM_IN && object)
		{
			if (!PangeaScript_DeleteObject(handle))
				(void)PangeaScript_UnregisterObject(handle);
		}
		return status;
	}

	if (!object && status == PANGEA_SCRIPT_OK)
		return PANGEA_SCRIPT_OK;
	if (!object)
		return status;
	if (lifecycle == PANGEA_SCRIPT_OBJECT_ACTIVATE || lifecycle == PANGEA_SCRIPT_OBJECT_STREAM_IN)
		object->enabled = true;
	else if (lifecycle == PANGEA_SCRIPT_OBJECT_DEACTIVATE)
		object->enabled = false;

	if (lifecycle == PANGEA_SCRIPT_OBJECT_DEACTIVATE)
	{
		if (gBackend)
			PangeaScriptBackend_ClearObjectState(gBackend, handle);
	}

	if (destructive)
	{
		if (!PangeaScript_UnregisterObject(handle))
			return status == PANGEA_SCRIPT_OK ? PANGEA_SCRIPT_BAD_ARGUMENT : status;
	}

	return status;
}

PangeaScriptStatus PangeaScript_ApplyObjectLifecycleToAll(const PangeaScriptFrameContext* frameContext, PangeaScriptObjectLifecycle lifecycle)
{
	PangeaScriptObjectHandle handles[PANGEA_SCRIPT_MAX_OBJECTS];
	int count;
	PangeaScriptStatus firstFailure = PANGEA_SCRIPT_OK;
	const bool destructive = lifecycle == PANGEA_SCRIPT_OBJECT_STREAM_OUT || lifecycle == PANGEA_SCRIPT_OBJECT_DESTROY;

	if (!frameContext || !lifecycle_event_name(lifecycle))
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Object lifecycle broadcast is incomplete");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (lifecycle == PANGEA_SCRIPT_OBJECT_CHECKPOINT_RESET && gBackend)
	{
		const char* previous=gRemovalReason;
		gRemovalReason="reset";
		PangeaScriptBackend_ClearResourceGroups(gBackend,(PangeaScriptObjectHandle){0},"checkpoint-reset");
		gRemovalReason=previous;
	}

	count = PangeaScript_GetRegisteredObjectCount();
	if (count > PANGEA_SCRIPT_MAX_OBJECTS)
		count = PANGEA_SCRIPT_MAX_OBJECTS;
	for (int i = 0; i < count; i++)
	{
		if (!PangeaScript_GetRegisteredObjectHandle(i, &handles[i]))
		{
			set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Could not snapshot registered object handles for lifecycle broadcast");
			return PANGEA_SCRIPT_RUNTIME_ERROR;
		}
	}

	for (int i = 0; i < count; i++)
	{
		if (!PangeaScript_ObjectExists(handles[i]))
			continue;
		PangeaScriptStatus status = PangeaScript_ApplyObjectLifecycle(handles[i], frameContext, lifecycle);
		if (status != PANGEA_SCRIPT_OK && firstFailure == PANGEA_SCRIPT_OK)
			firstFailure = status;
		if (status != PANGEA_SCRIPT_OK && !destructive)
			return status;
	}

	if (firstFailure == PANGEA_SCRIPT_OK)
		set_error(PANGEA_SCRIPT_OK, "");
	return firstFailure;
}

static PangeaScriptStatus prepare_gameplay_hook(
	const void* context,
	const void* result,
	const char* lifecycleEvent,
	PangeaScriptObjectHandle target)
{
	if (!context || !result)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Gameplay hook context and result are required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (!gInitialized)
	{
		set_error(PANGEA_SCRIPT_NOT_ENABLED, "Scripting host is not initialized");
		return PANGEA_SCRIPT_NOT_ENABLED;
	}
	if (reject_networked_execution() != PANGEA_SCRIPT_OK)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	if (gScriptsDisabled || !gBackend)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	if (!gScriptLoaded && !ensure_startup_script_loaded())
		return PANGEA_SCRIPT_FILE_NOT_FOUND;
	gHooksCalledCount++;
	return PANGEA_SCRIPT_OK;
}

PangeaScriptStatus PangeaScript_CallTriggerHook(const PangeaScriptTriggerContext* context, PangeaScriptTriggerResult* outResult)
{
	if (!outResult)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Trigger result is required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	memset(outResult, 0, sizeof(*outResult));
	PangeaScriptStatus ready = prepare_gameplay_hook(context, outResult, "trigger", context ? context->self : (PangeaScriptObjectHandle){0});
	if (ready != PANGEA_SCRIPT_OK) return ready;
	char error[PANGEA_SCRIPT_ERROR_CAPACITY] = {0};
	const bool previousFrameValid = gHasCurrentCallbackFrame;
	const PangeaScriptFrameContext previousFrame = gCurrentCallbackFrame;
	if (context)
	{
		gCurrentCallbackFrame.levelNum = context->levelNum;
		gCurrentCallbackFrame.frameNum = 0;
		gCurrentCallbackFrame.deltaSeconds = 0.0f;
		gCurrentCallbackFrame.levelTimeSeconds = 0.0f;
		gHasCurrentCallbackFrame = true;
	}
	PangeaScriptStatus status = PangeaScriptBackend_CallTriggerHook(gBackend, context, outResult, error, sizeof(error));
	gCurrentCallbackFrame = previousFrame;
	gHasCurrentCallbackFrame = previousFrameValid;
	set_backend_error(status, error);
	PangeaScript_RecordLifecycleEvent("trigger", context ? context->self : (PangeaScriptObjectHandle){0}, status);
	return status;
}

PangeaScriptStatus PangeaScript_CallPickupHook(const PangeaScriptPickupContext* context, PangeaScriptPickupResult* outResult)
{
	if (!outResult)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Pickup result is required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (!context)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Pickup context is required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (context->pickup.id > 0 && !resolve_object(context->pickup))
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Pickup handle is unknown or stale");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (context->player.id > 0 && !resolve_object(context->player))
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Pickup player handle is unknown or stale");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	memset(outResult, 0, sizeof(*outResult));
	PangeaScriptStatus ready = prepare_gameplay_hook(context, outResult, "pickup", context ? context->pickup : (PangeaScriptObjectHandle){0});
	if (ready != PANGEA_SCRIPT_OK) return ready;
	char error[PANGEA_SCRIPT_ERROR_CAPACITY] = {0};
	const bool previousFrameValid = gHasCurrentCallbackFrame;
	const PangeaScriptFrameContext previousFrame = gCurrentCallbackFrame;
	if (context)
	{
		gCurrentCallbackFrame.levelNum = context->levelNum;
		gCurrentCallbackFrame.frameNum = 0;
		gCurrentCallbackFrame.deltaSeconds = 0.0f;
		gCurrentCallbackFrame.levelTimeSeconds = 0.0f;
		gHasCurrentCallbackFrame = true;
	}
	PangeaScriptStatus status = PangeaScriptBackend_CallPickupHook(gBackend, context, outResult, error, sizeof(error));
	gCurrentCallbackFrame = previousFrame;
	gHasCurrentCallbackFrame = previousFrameValid;
	set_backend_error(status, error);
	PangeaScript_RecordLifecycleEvent("pickup", context->pickup, status);
	return status;
}

PangeaScriptStatus PangeaScript_CallWeaponHitHook(const PangeaScriptWeaponHitContext* context, PangeaScriptWeaponHitResult* outResult)
{
	if (!outResult)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Weapon-hit result is required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (!context)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Weapon-hit context is required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (context->weapon.id > 0 && !resolve_object(context->weapon))
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Weapon handle is unknown or stale");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (context->target.id > 0 && !resolve_object(context->target))
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Weapon target handle is unknown or stale");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	memset(outResult, 0, sizeof(*outResult));
	outResult->damage = context->damage;
	PangeaScriptStatus ready = prepare_gameplay_hook(context, outResult, "weaponHit", context ? context->target : (PangeaScriptObjectHandle){0});
	if (ready != PANGEA_SCRIPT_OK) return ready;
	const PangeaScriptCustomObjectDefinition* definition=PangeaScript_GetObjectDefinition(context->target);
	if (definition && definition->collisionPreset==PANGEA_SCRIPT_COLLISION_ENEMY &&
		!strcmp(PangeaScript_GetObjectLifeState(context->target),"dead"))
	{
		outResult->hasApplyDamage=true;
		outResult->applyDamage=false;
		return PANGEA_SCRIPT_OK;
	}
	char error[PANGEA_SCRIPT_ERROR_CAPACITY] = {0};
	const bool previousFrameValid = gHasCurrentCallbackFrame;
	const PangeaScriptFrameContext previousFrame = gCurrentCallbackFrame;
	if (context)
	{
		gCurrentCallbackFrame.levelNum = context->levelNum;
		gCurrentCallbackFrame.frameNum = 0;
		gCurrentCallbackFrame.deltaSeconds = 0.0f;
		gCurrentCallbackFrame.levelTimeSeconds = 0.0f;
		gHasCurrentCallbackFrame = true;
	}
	PangeaScriptStatus status = PangeaScriptBackend_CallWeaponHitHook(gBackend, context, outResult, error, sizeof(error));
	if (status == PANGEA_SCRIPT_OK) apply_scripted_hit(context,outResult);
	gCurrentCallbackFrame = previousFrame;
	gHasCurrentCallbackFrame = previousFrameValid;
	set_backend_error(status, error);
	PangeaScript_RecordLifecycleEvent("weaponHit", context->target, status);
	return status;
}

PangeaScriptStatus PangeaScript_CallDamageHook(const PangeaScriptDamageContext* context, PangeaScriptDamageResult* outResult)
{
	if (!outResult)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Damage result is required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	memset(outResult, 0, sizeof(*outResult));
	if (context)
		outResult->damage = context->damage;
	PangeaScriptStatus ready = prepare_gameplay_hook(context, outResult, "damage", context ? context->target : (PangeaScriptObjectHandle){0});
	if (ready != PANGEA_SCRIPT_OK) return ready;
	char error[PANGEA_SCRIPT_ERROR_CAPACITY] = {0};
	const bool previousFrameValid = gHasCurrentCallbackFrame;
	const PangeaScriptFrameContext previousFrame = gCurrentCallbackFrame;
	if (context)
	{
		gCurrentCallbackFrame.levelNum = context->levelNum;
		gCurrentCallbackFrame.frameNum = 0;
		gCurrentCallbackFrame.deltaSeconds = 0.0f;
		gCurrentCallbackFrame.levelTimeSeconds = 0.0f;
		gHasCurrentCallbackFrame = true;
	}
	PangeaScriptStatus status = PangeaScriptBackend_CallDamageHook(gBackend, context, outResult, error, sizeof(error));
	gCurrentCallbackFrame = previousFrame;
	gHasCurrentCallbackFrame = previousFrameValid;
	set_backend_error(status, error);
	PangeaScript_RecordLifecycleEvent("damage", context ? context->target : (PangeaScriptObjectHandle){0}, status);
	return status;
}

PangeaScriptStatus PangeaScript_CallDamageAppliedHook(const PangeaScriptDamageContext* context)
{
	if (!context)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Damage-applied hook context is required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	PangeaScriptStatus ready = prepare_gameplay_hook(context, context, "damageApplied", context ? context->target : (PangeaScriptObjectHandle){0});
	if (ready != PANGEA_SCRIPT_OK) return ready;
	char error[PANGEA_SCRIPT_ERROR_CAPACITY] = {0};
	const bool previousFrameValid = gHasCurrentCallbackFrame;
	const PangeaScriptFrameContext previousFrame = gCurrentCallbackFrame;
	gCurrentCallbackFrame.levelNum = context->levelNum;
	gCurrentCallbackFrame.frameNum = 0;
	gCurrentCallbackFrame.deltaSeconds = 0.0f;
	gCurrentCallbackFrame.levelTimeSeconds = 0.0f;
	gHasCurrentCallbackFrame = true;
	PangeaScriptStatus status = PangeaScriptBackend_CallDamageAppliedHook(gBackend, context, error, sizeof(error));
	gCurrentCallbackFrame = previousFrame;
	gHasCurrentCallbackFrame = previousFrameValid;
	set_backend_error(status, error);
	PangeaScript_RecordLifecycleEvent("damageApplied", context->target, status);
	return status;
}

PangeaScriptStatus PangeaScript_CallPlayerEvent(const PangeaScriptPlayerEventContext* context, const char* event)
{
	if (!context || !event || !event[0])
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Player event context and event name are required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if ((strcmp(event, "onCheckpointReached") == 0 || strcmp(event, "onLapComplete") == 0 || strcmp(event, "onRaceFinish") == 0) && context->eventValue < 0)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Player race event value must be non-negative");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (strcmp(event, "onObjectiveComplete") == 0 && (context->eventValue < 0 || context->eventValue > 2))
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Objective outcome must be 0 (win), 1 (loss), or 2 (draw)");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	PangeaScriptStatus ready = prepare_gameplay_hook(context, context, event, context ? context->player : (PangeaScriptObjectHandle){0});
	if (ready != PANGEA_SCRIPT_OK) return ready;
	char error[PANGEA_SCRIPT_ERROR_CAPACITY] = {0};
	const bool previousFrameValid = gHasCurrentCallbackFrame;
	const PangeaScriptFrameContext previousFrame = gCurrentCallbackFrame;
	gCurrentCallbackFrame.levelNum = context->levelNum;
	gCurrentCallbackFrame.frameNum = 0;
	gCurrentCallbackFrame.deltaSeconds = 0.0f;
	gCurrentCallbackFrame.levelTimeSeconds = 0.0f;
	gHasCurrentCallbackFrame = true;
	PangeaScriptStatus status = PangeaScriptBackend_CallPlayerEvent(gBackend, context, event, error, sizeof(error));
	gCurrentCallbackFrame = previousFrame;
	gHasCurrentCallbackFrame = previousFrameValid;
	set_backend_error(status, error);
	PangeaScript_RecordLifecycleEvent(event, context->player, status);
	return status;
}

void PangeaScript_ExpireTriggerContacts(const PangeaScriptFrameContext* frameContext)
{
	if (!frameContext) return;
	for (int i = 0; i < PANGEA_SCRIPT_MAX_TRIGGER_CONTACTS; i++)
	{
		PangeaScriptTriggerContact* contact = &gTriggerContacts[i];
		if (!contact->active) continue;
		if (!resolve_object(contact->self))
		{
			contact->active = false;
			continue;
		}
		bool otherExists = contact->other.id == 0 || resolve_registered_object(contact->other);
		if (otherExists && contact->levelNum == frameContext->levelNum &&
			frameContext->frameNum >= contact->lastFrame &&
			frameContext->frameNum - contact->lastFrame <= 1U)
			continue;
		PangeaScriptObjectFrameResult ignoredResult;
		PangeaScriptObjectHandle self = contact->self;
		PangeaScriptObjectHandle other = otherExists ? contact->other : (PangeaScriptObjectHandle){0};
		unsigned int sideBits = contact->sideBits;
		contact->active = false;
		(void) call_object_event(self, frameContext, "triggerExit", false, 0, other, other.id > 0, sideBits, &ignoredResult);
	}
}

static PangeaScriptStatus queue_deferred_deletion(PangeaScriptObjectHandle handle, int levelNum)
{
	if (!resolve_object(handle))
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Deferred deletion target is unknown or stale");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	for (int i = 0; i < PANGEA_SCRIPT_DEFERRED_ACTION_CAPACITY; i++)
	{
		if (gDeferredDeletions[i].active && same_object_handle(gDeferredDeletions[i].handle, handle))
			return PANGEA_SCRIPT_OK;
	}
	for (int i = 0; i < PANGEA_SCRIPT_DEFERRED_ACTION_CAPACITY; i++)
	{
		if (!gDeferredDeletions[i].active)
		{
			gDeferredDeletions[i] = (PangeaScriptDeferredDeletion){
				.active = true,
				.levelNum = levelNum,
				.handle = handle,
			};
			return PANGEA_SCRIPT_OK;
		}
	}
	set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Deferred action queue is full");
	return PANGEA_SCRIPT_RUNTIME_ERROR;
}

PangeaScriptStatus PangeaScript_ApplyDeferredActions(const PangeaScriptFrameContext* frameContext)
{
	PangeaScriptStatus firstFailure = PANGEA_SCRIPT_OK;
	if (!frameContext)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Deferred action frame context is required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	for (int i = 0; i < PANGEA_SCRIPT_DEFERRED_ACTION_CAPACITY; i++)
	{
		PangeaScriptDeferredDeletion action = gDeferredDeletions[i];
		if (!action.active)
			continue;
		gDeferredDeletions[i].active = false;
		if (action.levelNum != frameContext->levelNum || !resolve_object(action.handle))
			continue;
		if (!PangeaScript_DeleteObject(action.handle) && firstFailure == PANGEA_SCRIPT_OK)
			firstFailure = PANGEA_SCRIPT_RUNTIME_ERROR;
	}
	if (firstFailure != PANGEA_SCRIPT_OK)
		set_error(firstFailure, "A deferred object action could not be applied");
	else
		set_error(PANGEA_SCRIPT_OK, "");
	return firstFailure;
}

static bool call_object_trigger(PangeaScriptObjectHandle handle, const PangeaScriptFrameContext* frameContext, unsigned int sideBits, bool defaultSolid, PangeaScriptObjectHandle other, int playerNum)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object || !frameContext || !object->ops || !object->ops->getPosition)
		return defaultSolid;
	PangeaScriptVector3 position;
	if (!object->ops->getPosition(object->nativeObject, &position))
		return defaultSolid;
	PangeaScriptTriggerContext context = {
		.levelNum = frameContext->levelNum,
		.playerNum = playerNum,
		.triggerId = object->objectType,
		.self = handle,
		.other = other,
		.position = position,
		.sideBits = sideBits,
	};
	PangeaScriptTriggerResult result;
	PangeaScriptStatus status = PangeaScript_CallTriggerHook(&context, &result);
	if (!resolve_object(handle))
		return status == PANGEA_SCRIPT_OK && result.hasSolid ? result.solid : defaultSolid;
	const char* objectEvent = record_trigger_contact(handle, other, sideBits, frameContext) ? "triggerStay" : "triggerEnter";
	PangeaScriptObjectFrameResult objectResult;
	(void) call_object_event(
		handle,
		frameContext,
		objectEvent,
		false,
		0,
		other,
		other.id > 0 && resolve_registered_object(other),
		sideBits,
		&objectResult);
	if (!resolve_object(handle))
		return status == PANGEA_SCRIPT_OK && result.hasSolid ? result.solid : defaultSolid;
	const PangeaScriptCustomObjectDefinition* definition = PangeaScript_GetCustomObjectDefinition(context.triggerId);
	if (definition && definition->collisionPreset == PANGEA_SCRIPT_COLLISION_PICKUP)
	{
		PangeaScriptPickupContext pickupContext = {
			.levelNum = frameContext->levelNum,
			.playerNum = playerNum,
			.pickupId = object->objectType,
			.pickup = handle,
			.player = other,
			.position = position,
		};
		PangeaScriptPickupResult pickupResult;
		if (PangeaScript_CallPickupHook(&pickupContext, &pickupResult) == PANGEA_SCRIPT_OK && pickupResult.hasConsumePickup && pickupResult.consumePickup)
			(void)queue_deferred_deletion(handle, frameContext->levelNum);
	}
	if (status != PANGEA_SCRIPT_OK)
		return defaultSolid;
	if (result.deleteSelf)
		PangeaScript_DeleteObject(handle);
	if (result.deleteOther && PangeaScript_ObjectExists(other))
		PangeaScript_DeleteObject(other);
	return result.hasSolid ? result.solid : defaultSolid;
}

bool PangeaScript_CallObjectTrigger(PangeaScriptObjectHandle handle, const PangeaScriptFrameContext* frameContext, unsigned int sideBits, bool defaultSolid)
{
	return call_object_trigger(handle, frameContext, sideBits, defaultSolid, (PangeaScriptObjectHandle){0}, -1);
}

bool PangeaScript_CallObjectTriggerWithOther(PangeaScriptObjectHandle handle, const PangeaScriptFrameContext* frameContext, unsigned int sideBits, bool defaultSolid, PangeaScriptObjectHandle other)
{
	return call_object_trigger(handle, frameContext, sideBits, defaultSolid, other, other.id > 0 ? 0 : -1);
}

bool PangeaScript_CallObjectTriggerWithOtherAndPlayer(PangeaScriptObjectHandle handle, const PangeaScriptFrameContext* frameContext, unsigned int sideBits, bool defaultSolid, PangeaScriptObjectHandle other, int playerNum)
{
	if (playerNum < -1)
		return defaultSolid;
	return call_object_trigger(handle, frameContext, sideBits, defaultSolid, other, playerNum);
}

void PangeaScript_ResetObjects(void)
{
	reset_objects();
}

PangeaScriptStatus PangeaScript_RegisterObject(const PangeaScriptObjectRegistration* registration, PangeaScriptObjectHandle* outHandle)
{
	if (!registration || !registration->nativeObject || !registration->ops || !registration->ops->getPosition)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Object registration is incomplete");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}

	if (registration->tagCount < 0 || registration->tagCount > PANGEA_SCRIPT_MAX_OBJECT_TAGS)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Object registration has an invalid tag count");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (registration->tagCount > 0 && !registration->tags)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Object registration has tags but no tag array");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	for (int i = 0; i < registration->tagCount; i++)
	{
		if (!registration->tags[i] || !registration->tags[i][0])
		{
			set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Object registration contains an empty tag");
			return PANGEA_SCRIPT_BAD_ARGUMENT;
		}
		if (strlen(registration->tags[i]) >= PANGEA_SCRIPT_OBJECT_TAG_CAPACITY)
		{
			set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Object registration contains a tag that is too long");
			return PANGEA_SCRIPT_BAD_ARGUMENT;
		}
	}
	if (registration->objectType && strlen(registration->objectType) >= PANGEA_SCRIPT_OBJECT_TYPE_CAPACITY)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Object registration contains an object type that is too long");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (registration->definitionId && strlen(registration->definitionId) >= PANGEA_SCRIPT_OBJECT_TYPE_CAPACITY)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Object registration contains a definition ID that is too long");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}

	int freeIndex = -1;
	for (int i = 0; i < PANGEA_SCRIPT_MAX_OBJECTS; i++)
	{
		RegisteredObject* object = &gRegisteredObjects[i];
		if (object->active)
		{
			if (object->nativeObject == registration->nativeObject)
			{
				configure_registered_object(object, registration, true);
				if (outHandle)
				{
					outHandle->id = i + 1;
					outHandle->generation = object->generation;
				}
				set_error(PANGEA_SCRIPT_OK, "");
				return PANGEA_SCRIPT_OK;
			}
			continue;
		}

		if (freeIndex < 0)
			freeIndex = i;
	}

	if (freeIndex < 0)
	{
		set_error(PANGEA_SCRIPT_BUDGET_EXCEEDED, "Registered object capacity exceeded");
		return PANGEA_SCRIPT_BUDGET_EXCEEDED;
	}

	RegisteredObject* object = &gRegisteredObjects[freeIndex];
	configure_registered_object(object, registration, false);
	if (outHandle)
	{
		outHandle->id = freeIndex + 1;
		outHandle->generation = object->generation;
	}
	set_error(PANGEA_SCRIPT_OK, "");
	return PANGEA_SCRIPT_OK;
}

PangeaScriptStatus PangeaScript_RegisterScriptedObject(const char* id, float x, float y, float z, PangeaScriptObjectHandle* outHandle)
{
	if (gRetiringRuntime)
	{
		if (outHandle) *outHandle = (PangeaScriptObjectHandle){0};
		set_error(PANGEA_SCRIPT_INCOMPATIBLE_ITEM, "Cannot spawn objects while retiring the committed script runtime");
		return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	}
	if (!id || !id[0])
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Scripted object ID is required");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (!isfinite(x) || !isfinite(y) || !isfinite(z))
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Scripted object position must contain finite coordinates");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (reject_networked_execution() != PANGEA_SCRIPT_OK)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	if (gGameInfo.spawnScripted)
	{
		PangeaScriptStatus status;
		PangeaScriptFrameContext spawnFrame = gHasCurrentCallbackFrame ? gCurrentCallbackFrame : (PangeaScriptFrameContext){0};
		PangeaScriptObjectHandle spawnedHandle = {0};
		PangeaScriptObjectHandle* callbackHandle = outHandle ? outHandle : &spawnedHandle;
		*callbackHandle = (PangeaScriptObjectHandle){0};
		PangeaScriptObjectHandle costOwner = {0};
		PangeaScriptBackend_GetCallbackOwner(gBackend, &costOwner);
		PangeaNativeMeasurement cost = PangeaNativeCosts_Begin(PANGEA_NATIVE_SCRIPTED_SPAWN, PangeaScriptBackend_GetCallbackSource(gBackend), costOwner);
		status = gGameInfo.spawnScripted(id, x, y, z, callbackHandle);
		PangeaNativeCosts_End(cost);
		if (status == PANGEA_SCRIPT_OK && (callbackHandle->id <= 0 || callbackHandle->generation == 0))
		{
			set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Scripted spawn callback returned an invalid object handle");
			return PANGEA_SCRIPT_RUNTIME_ERROR;
		}
		if (status == PANGEA_SCRIPT_OK)
		{
			RegisteredObject* object = resolve_registered_object(*callbackHandle);
			if (object)
			{
				object->scriptCreated = true;
				if (copy_string(object->definitionIdStorage, sizeof(object->definitionIdStorage), id))
					object->definitionId = object->definitionIdStorage;
			}
			status = PangeaScript_CallObjectEvent(*callbackHandle, &spawnFrame, "spawn");
			if (status == PANGEA_SCRIPT_OK && !PangeaScript_ObjectExists(*callbackHandle))
				status = PANGEA_SCRIPT_RUNTIME_ERROR;
		}
		if (status != PANGEA_SCRIPT_OK)
		{
			if (PangeaScript_ObjectExists(*callbackHandle))
			{
				if (!PangeaScript_DeleteObject(*callbackHandle))
					(void)PangeaScript_UnregisterObject(*callbackHandle);
			}
			if (outHandle)
				*outHandle = (PangeaScriptObjectHandle){0};
		}
		if (status == PANGEA_SCRIPT_OK)
			assign_spawned_object_owner(*callbackHandle);
		return status;
	}

	int freeIndex = -1;
	for (int i = 0; i < PANGEA_SCRIPT_MAX_SCRIPTED_OBJECTS; i++)
	{
		if (!gScriptedObjects[i].active)
		{
			freeIndex = i;
			break;
		}
	}
	if (freeIndex < 0)
	{
		set_error(PANGEA_SCRIPT_BUDGET_EXCEEDED, "Scripted object capacity exceeded");
		return PANGEA_SCRIPT_BUDGET_EXCEEDED;
	}

	ScriptedObjectState* state = &gScriptedObjects[freeIndex];
	state->active = true;
	gScriptedObjectCount++;
	state->position.x = x;
	state->position.y = y;
	state->position.z = z;
	state->velocity = (PangeaScriptVector3){0};
	state->rotation = (PangeaScriptVector3){0};
	state->scale = 1.0f;
	state->animation = -1;
	state->animationSpeed = 1.0f;
	state->animationBlendSeconds = 0.0f;
	state->collisionEnabled = true;
	state->animationName[0] = '\0';
	snprintf(state->id, sizeof(state->id), "%s", id ? id : "");

	PangeaScriptObjectRegistration reg = {
		.nativeObject = state,
		.ops = &kScriptedOps,
		.objectType = state->id,
		.tags = NULL,
		.tagCount = 0,
		.capabilityLevel = PANGEA_SCRIPT_CAPABILITY_FULL
	};

	PangeaScriptObjectHandle spawnedHandle = {0};
	PangeaScriptObjectHandle* callbackHandle = outHandle ? outHandle : &spawnedHandle;
	PangeaScriptStatus status = PangeaScript_RegisterObject(&reg, callbackHandle);
	if (status != PANGEA_SCRIPT_OK)
		return status;
	RegisteredObject* object = resolve_registered_object(*callbackHandle);
	if (object) object->scriptCreated = true;
	if (gBackend && gScriptLoaded)
	{
		PangeaScriptFrameContext spawnFrame = gHasCurrentCallbackFrame ? gCurrentCallbackFrame : (PangeaScriptFrameContext){0};
		status = PangeaScript_CallObjectEvent(*callbackHandle, &spawnFrame, "spawn");
		if (status == PANGEA_SCRIPT_OK && !PangeaScript_ObjectExists(*callbackHandle))
			status = PANGEA_SCRIPT_RUNTIME_ERROR;
	}
	if (status != PANGEA_SCRIPT_OK)
	{
		if (PangeaScript_ObjectExists(*callbackHandle))
		{
			if (!PangeaScript_DeleteObject(*callbackHandle))
				(void) PangeaScript_UnregisterObject(*callbackHandle);
		}
		if (outHandle)
			*outHandle = (PangeaScriptObjectHandle){0};
		return status;
	}
	assign_spawned_object_owner(*callbackHandle);
	return status;
}

bool PangeaScript_UnregisterObject(PangeaScriptObjectHandle handle)
{
	RegisteredObject* object = resolve_registered_object(handle);
	if (!object)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Object handle is unknown or stale");
		return false;
	}

	observe_object_death(handle, object);
	queue_object_notice(handle, false, object->removalReason ? object->removalReason : object->deathNotified ? "killed" : "unknown");
	cleanup_owned_children(handle);
	if (gBackend)
		PangeaScriptBackend_ClearObjectState(gBackend, handle);
	if (object->controlToken) (void) PangeaScript_ReleaseObjectControl(handle, object->controlToken);
	for (int i = 0; i < PANGEA_SCRIPT_MAX_OBJECTS; i++)
	{
		RegisteredObject* child = &gRegisteredObjects[i];
		if (child->active && child->controlToken && child->controlOwner.id == handle.id &&
			child->controlOwner.generation == handle.generation)
			(void) PangeaScript_ReleaseObjectControl((PangeaScriptObjectHandle){i + 1, child->generation}, child->controlToken);
	}
	clear_trigger_contacts_for_handle(handle);
	release_scripted_object_state(object);
	clear_registered_object(object);
	set_error(PANGEA_SCRIPT_OK, "");
	return true;
}

bool PangeaScript_ObjectExists(PangeaScriptObjectHandle handle)
{
	return resolve_registered_object(handle) != NULL;
}

bool PangeaScript_GetObjectKinematicDelta(PangeaScriptObjectHandle handle,PangeaScriptVector3* delta)
{
	RegisteredObject* object=resolve_registered_object(handle);
	if (!object || !delta || !object->kinematicVelocity) return false;
	*delta=object->kinematicDelta; return true;
}

int PangeaScript_GetScriptedObjectCount(void)
{
	return gScriptedObjectCount;
}

bool PangeaScript_GetObjectNativeObject(PangeaScriptObjectHandle handle, void** outNativeObject)
{
	RegisteredObject* object;

	if (!outNativeObject)
		return false;

	object = resolve_registered_object(handle);
	if (!object || !object->nativeObject)
		return false;

	*outNativeObject = object->nativeObject;
	return true;
}

static bool valid_object_source(const PangeaScriptObjectSource* source)
{
	if (!source || source->kind < PANGEA_SCRIPT_SOURCE_TERRAIN || source->kind > PANGEA_SCRIPT_SOURCE_MAP)
		return false;
	if (!isfinite(source->x) || !isfinite(source->y) || !isfinite(source->z) || !isfinite(source->placement))
		return false;
	if (source->itemIndex < 0 || source->nativeType < 0)
		return false;
	if (source->kind == PANGEA_SCRIPT_SOURCE_SPLINE)
		return source->splineNum >= 0 && source->placement >= 0.0f && source->placement <= 1.0f;
	return source->splineNum == 0 && source->placement == 0.0f;
}

PangeaScriptStatus PangeaScript_AssociateObjectSource(PangeaScriptObjectHandle handle, const PangeaScriptObjectSource* source)
{
	RegisteredObject* object = resolve_registered_object(handle);
	if (!object || !source)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Object source association received an unknown handle or incomplete source");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (!valid_object_source(source))
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Object source association contains an invalid source identity");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	object->source = *source;
	set_error(PANGEA_SCRIPT_OK, "");
	return PANGEA_SCRIPT_OK;
}

bool PangeaScript_GetObjectSource(PangeaScriptObjectHandle handle, PangeaScriptObjectSource* outSource)
{
	RegisteredObject* object = resolve_registered_object(handle);
	if (!object || !outSource || object->source.kind == PANGEA_SCRIPT_SOURCE_NONE)
		return false;
	*outSource = object->source;
	return true;
}

static bool source_matches(const PangeaScriptObjectSource* expected, const PangeaScriptObjectSource* actual)
{
	if (!expected || !actual || expected->kind != actual->kind ||
		expected->itemIndex != actual->itemIndex || expected->nativeType != actual->nativeType)
		return false;
	if (expected->kind == PANGEA_SCRIPT_SOURCE_SPLINE &&
		(expected->splineNum != actual->splineNum || fabsf(expected->placement - actual->placement) > 0.0001f))
		return false;
	return fabsf(expected->x - actual->x) <= 0.5f &&
		fabsf(expected->y - actual->y) <= 0.5f &&
		fabsf(expected->z - actual->z) <= 0.5f;
}

bool PangeaScript_FindObjectBySource(const PangeaScriptObjectSource* source, PangeaScriptObjectHandle* outHandle)
{
	if (!outHandle || !valid_object_source(source))
		return false;
	for (int i = 0; i < PANGEA_SCRIPT_MAX_OBJECTS; i++)
	{
		RegisteredObject* object = &gRegisteredObjects[i];
		if (!object->active || !source_matches(source, &object->source))
			continue;
		*outHandle = (PangeaScriptObjectHandle){i + 1, object->generation};
		return true;
	}
	return false;
}

int PangeaScript_GetRegisteredObjectCount(void)
{
	int count = 0;
	for (int i = 0; i < PANGEA_SCRIPT_MAX_OBJECTS; i++)
		if (gRegisteredObjects[i].active) count++;
	return count;
}

bool PangeaScript_GetRegisteredObjectHandle(int index, PangeaScriptObjectHandle* outHandle)
{
	if (index < 0 || !outHandle) return false;
	int activeIndex = 0;
	for (int i = 0; i < PANGEA_SCRIPT_MAX_OBJECTS; i++)
	{
		if (!gRegisteredObjects[i].active) continue;
		if (activeIndex++ != index) continue;
		*outHandle = (PangeaScriptObjectHandle){i + 1, gRegisteredObjects[i].generation};
		return true;
	}
	return false;
}

int PangeaScript_GetObjectTagCount(PangeaScriptObjectHandle handle)
{
	RegisteredObject* object = resolve_object(handle);
	return object ? object->tagCount : 0;
}

const char* PangeaScript_GetObjectTag(PangeaScriptObjectHandle handle, int index)
{
	RegisteredObject* object = resolve_object(handle);
	return object && index >= 0 && index < object->tagCount ? object->tags[index] : NULL;
}

const char* PangeaScript_GetObjectType(PangeaScriptObjectHandle handle)
{
	RegisteredObject* object = resolve_object(handle);
	return object ? object->objectType : NULL;
}

const char* PangeaScript_GetObjectCategory(PangeaScriptObjectHandle handle)
{
	RegisteredObject* object = resolve_object(handle);
	const char* fallback = NULL;

	if (!object)
		return NULL;
	if (object->source.kind != PANGEA_SCRIPT_SOURCE_NONE)
	{
		for (int i = 0; i < gNativeItemCount; i++)
		{
			const PangeaScriptNativeItem* item = &gNativeItems[i];
			if (item->nativeType != object->source.nativeType || !item->category)
				continue;
			if (strcmp(item->category, "terrain") != 0 && strcmp(item->category, "map") != 0)
				return item->category;
			fallback = item->category;
		}
	}
	if (object->tagCount > 0 && object->tags[0])
		return strcmp(object->tags[0], "customObject") == 0 ? "scripted" : object->tags[0];
	if (fallback)
		return fallback;
	return object->objectType ? "scripted" : NULL;
}

static bool finish_object_command(
	const char* commandId,
	PangeaScriptObjectHandle handle,
	bool success,
	PangeaScriptStatus failureStatus,
	const char* failureMessage)
{
	PangeaScriptStatus status = success ? PANGEA_SCRIPT_OK : failureStatus;
	if (success)
	{
		set_error(PANGEA_SCRIPT_OK, "");
		PangeaScript_RecordCommandWithMessage(commandId, handle, status, gLastError);
		return true;
	}
	set_error(failureStatus, failureMessage);
	PangeaScript_RecordCommandWithMessage(commandId, handle, status, gLastError);
	return false;
}

static bool is_finite_vector(const PangeaScriptVector3* vector)
{
	return vector && isfinite(vector->x) && isfinite(vector->y) && isfinite(vector->z);
}

bool PangeaScript_GetObjectPosition(PangeaScriptObjectHandle handle, PangeaScriptVector3* outPosition)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object || !outPosition || !object->ops || !object->ops->getPosition)
		return false;

	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_READ_ONLY)
	{
		set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks read capability level");
		return false;
	}

	return object->ops->getPosition(object->nativeObject, outPosition);
}

bool PangeaScript_GetObjectVelocity(PangeaScriptObjectHandle handle, PangeaScriptVector3* outVelocity)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object || !outVelocity || !object->ops || !object->ops->getVelocity)
		return false;
	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_READ_ONLY)
	{
		set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks read capability level");
		return false;
	}
	return object->ops->getVelocity(object->nativeObject, outVelocity);
}

bool PangeaScript_GetObjectRotation(PangeaScriptObjectHandle handle, PangeaScriptVector3* outRotation)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object || !outRotation || !object->ops || !object->ops->getRotation)
		return false;
	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_READ_ONLY)
	{
		set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks read capability level");
		return false;
	}
	return object->ops->getRotation(object->nativeObject, outRotation);
}

bool PangeaScript_GetObjectScale(PangeaScriptObjectHandle handle, float* outScale)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object || !outScale || !object->ops || !object->ops->getScale)
		return false;
	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_READ_ONLY)
	{
		set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks read capability level");
		return false;
	}
	return object->ops->getScale(object->nativeObject, outScale);
}

bool PangeaScript_GetObjectAnimation(PangeaScriptObjectHandle handle, int* outAnimation)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object || !outAnimation || !object->ops || !object->ops->getAnimation)
		return false;
	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_READ_ONLY)
	{
		set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks read capability level");
		return false;
	}
	return object->ops->getAnimation(object->nativeObject, outAnimation);
}

bool PangeaScript_GetObjectAnimationSpeed(PangeaScriptObjectHandle handle, float* outSpeed)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object || !outSpeed || !object->ops || !object->ops->getAnimationSpeed)
		return false;
	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_READ_ONLY)
	{
		set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks read capability level");
		return false;
	}
	return object->ops->getAnimationSpeed(object->nativeObject, outSpeed);
}

bool PangeaScript_GetObjectAnimationFrame(PangeaScriptObjectHandle handle, int* outFrame)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object || !outFrame || !object->ops || !object->ops->getAnimationFrame)
		return false;
	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_READ_ONLY)
	{
		set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks read capability level");
		return false;
	}
	return object->ops->getAnimationFrame(object->nativeObject, outFrame);
}

bool PangeaScript_GetObjectActive(PangeaScriptObjectHandle handle, bool* outActive)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object || !outActive || !object->ops || !object->ops->getActive)
		return false;
	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_READ_ONLY)
	{
		set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks read capability level");
		return false;
	}
	return object->ops->getActive(object->nativeObject, outActive);
}

bool PangeaScript_GetObjectHealth(PangeaScriptObjectHandle handle, float* outHealth)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object || !outHealth || !object->ops || !object->ops->getHealth)
		return false;

	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_READ_ONLY)
	{
		set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks read capability level");
		return false;
	}
	return object->ops->getHealth(object->nativeObject, outHealth);
}

bool PangeaScript_GetObjectDamage(PangeaScriptObjectHandle handle, float* outDamage)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object || !outDamage || !object->ops || !object->ops->getDamage)
		return false;

	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_READ_ONLY)
	{
		set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks read capability level");
		return false;
	}
	return object->ops->getDamage(object->nativeObject, outDamage);
}

bool PangeaScript_GetObjectCollisionEnabled(PangeaScriptObjectHandle handle, bool* outEnabled)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object || !outEnabled || !object->ops || !object->ops->getCollisionEnabled)
		return false;
	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_READ_ONLY)
	{
		set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks read capability level");
		return false;
	}
	return object->ops->getCollisionEnabled(object->nativeObject, outEnabled);
}

bool PangeaScript_SetObjectPosition(PangeaScriptObjectHandle handle, const PangeaScriptVector3* position)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object)
		return finish_object_command("pangea.object.setPosition", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Object handle is unknown or stale");
	if (!is_finite_vector(position))
		return finish_object_command("pangea.object.setPosition", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Object position must contain finite coordinates");
	if (!object->ops || !object->ops->setPosition)
		return finish_object_command("pangea.object.setPosition", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Object does not support position commands");

	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_BASE)
		return finish_object_command("pangea.object.setPosition", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks transform/position capability level");

	return finish_object_command("pangea.object.setPosition", handle, object->ops->setPosition(object->nativeObject, position), PANGEA_SCRIPT_RUNTIME_ERROR, "Native object rejected the position command");
}

bool PangeaScript_SetObjectPositionOffset(PangeaScriptObjectHandle handle, const PangeaScriptVector3* offset)
{
	if (!gCurrentObjectFrameResult || !gHasCurrentCallbackObject ||
		handle.id != gCurrentCallbackObject.id || handle.generation != gCurrentCallbackObject.generation)
		return finish_object_command("pangea.object.setPositionOffset", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Object position offset commands are only valid for the current object during onObjectFrame");
	RegisteredObject* object = resolve_object(handle);
	if (!object)
		return finish_object_command("pangea.object.setPositionOffset", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Object handle is unknown or stale");
	if (!is_finite_vector(offset))
		return finish_object_command("pangea.object.setPositionOffset", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Object position offset must contain finite coordinates");
	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_BASE)
		return finish_object_command("pangea.object.setPositionOffset", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks transform/position capability level");
	gCurrentObjectFrameResult->hasPositionOffset = true;
	gCurrentObjectFrameResult->positionOffset = *offset;
	return finish_object_command("pangea.object.setPositionOffset", handle, true, PANGEA_SCRIPT_RUNTIME_ERROR, "");
}

bool PangeaScript_SetObjectVelocity(PangeaScriptObjectHandle handle, const PangeaScriptVector3* velocity)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object)
		return finish_object_command("pangea.object.setVelocity", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Object handle is unknown or stale");
	if (!is_finite_vector(velocity))
		return finish_object_command("pangea.object.setVelocity", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Object velocity must contain finite coordinates");
	if (!object->ops || !object->ops->setVelocity)
		return finish_object_command("pangea.object.setVelocity", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Object does not support velocity commands");

	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_FULL)
		return finish_object_command("pangea.object.setVelocity", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks movable/velocity capability level");

	return finish_object_command("pangea.object.setVelocity", handle, object->ops->setVelocity(object->nativeObject, velocity), PANGEA_SCRIPT_RUNTIME_ERROR, "Native object rejected the velocity command");
}

bool PangeaScript_SetObjectRotation(PangeaScriptObjectHandle handle, const PangeaScriptVector3* rotation)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object)
		return finish_object_command("pangea.object.setRotation", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Object handle is unknown or stale");
	if (!is_finite_vector(rotation))
		return finish_object_command("pangea.object.setRotation", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Object rotation must contain finite coordinates");
	if (!object->ops || !object->ops->setRotation)
		return finish_object_command("pangea.object.setRotation", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Object does not support rotation commands");
	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_BASE)
		return finish_object_command("pangea.object.setRotation", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks transform/rotation capability level");
	return finish_object_command("pangea.object.setRotation", handle, object->ops->setRotation(object->nativeObject, rotation), PANGEA_SCRIPT_RUNTIME_ERROR, "Native object rejected the rotation command");
}

bool PangeaScript_SetObjectScale(PangeaScriptObjectHandle handle, float scale)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object)
		return finish_object_command("pangea.object.setScale", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Object handle is unknown or stale");
	if (!isfinite(scale) || scale < 0.000001f || scale > 100.0f)
		return finish_object_command("pangea.object.setScale", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Object scale must be finite and between 0.000001 and 100");
	if (!object->ops || !object->ops->setScale)
		return finish_object_command("pangea.object.setScale", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Object does not support scale commands");
	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_BASE)
		return finish_object_command("pangea.object.setScale", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks transform/scale capability level");
	return finish_object_command("pangea.object.setScale", handle, object->ops->setScale(object->nativeObject, scale), PANGEA_SCRIPT_RUNTIME_ERROR, "Native object rejected the scale command");
}

bool PangeaScript_SetObjectAnimation(PangeaScriptObjectHandle handle, int animation, float speed, float blendSeconds)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object)
		return finish_object_command("pangea.object.setAnimation", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Object handle is unknown or stale");
	if (animation < 0 || !isfinite(speed) || speed < 0.0f || !isfinite(blendSeconds) || blendSeconds < 0.0f)
		return finish_object_command("pangea.object.setAnimation", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Animation must be non-negative and finite");
	if (!object->ops || !object->ops->setAnimation)
		return finish_object_command("pangea.object.setAnimation", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Object does not support numeric animation commands");
	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_FULL)
		return finish_object_command("pangea.object.setAnimation", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks animation capability level");
	return finish_object_command("pangea.object.setAnimation", handle, object->ops->setAnimation(object->nativeObject, animation, speed, blendSeconds), PANGEA_SCRIPT_RUNTIME_ERROR, "Native object rejected the animation command");
}

bool PangeaScript_SetObjectAnimationNamed(PangeaScriptObjectHandle handle, const char* animation, float speed, float blendSeconds)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object)
		return finish_object_command("pangea.object.setAnimation", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Object handle is unknown or stale");
	if (!animation || !animation[0] || !isfinite(speed) || speed < 0.0f || !isfinite(blendSeconds) || blendSeconds < 0.0f)
		return finish_object_command("pangea.object.setAnimation", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Animation name and values must be valid and finite");
	if (!object->ops || !object->ops->setAnimationNamed)
		return finish_object_command("pangea.object.setAnimation", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Object does not support named animation commands");
	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_FULL)
		return finish_object_command("pangea.object.setAnimation", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks animation capability level");
	return finish_object_command("pangea.object.setAnimation", handle, object->ops->setAnimationNamed(object->nativeObject, animation, speed, blendSeconds), PANGEA_SCRIPT_RUNTIME_ERROR, "Native object rejected the named animation command");
}

bool PangeaScript_SetObjectCollisionEnabled(PangeaScriptObjectHandle handle, bool enabled)
{
	RegisteredObject* object = resolve_object(handle);
	if (!object)
		return finish_object_command("pangea.object.setCollisionEnabled", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Object handle is unknown or stale");
	if (!object->ops || !object->ops->setCollisionEnabled)
		return finish_object_command("pangea.object.setCollisionEnabled", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Object does not support collision commands");
	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_BASE)
		return finish_object_command("pangea.object.setCollisionEnabled", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks collision capability level");
	return finish_object_command("pangea.object.setCollisionEnabled", handle, object->ops->setCollisionEnabled(object->nativeObject, enabled), PANGEA_SCRIPT_RUNTIME_ERROR, "Native object rejected the collision command");
}

bool PangeaScript_SetObjectActive(PangeaScriptObjectHandle handle, bool active)
{
	RegisteredObject* object = resolve_registered_object(handle);
	bool nativeApplied = false;
	if (!object)
		return finish_object_command("pangea.object.setActive", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Object handle is unknown or stale");
	if (object->enabled == active)
		return finish_object_command("pangea.object.setActive", handle, true, PANGEA_SCRIPT_RUNTIME_ERROR, "");
	if (object->ops && object->ops->setActive)
	{
		if (!object->ops->setActive(object->nativeObject, active))
			return finish_object_command("pangea.object.setActive", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Native object rejected the active-state command");
		nativeApplied = true;
	}
	if (gBackend && gScriptLoaded && gHasCurrentCallbackFrame)
	{
		PangeaScriptStatus status = PangeaScript_ApplyObjectLifecycle(
			handle,
			&gCurrentCallbackFrame,
			active ? PANGEA_SCRIPT_OBJECT_ACTIVATE : PANGEA_SCRIPT_OBJECT_DEACTIVATE);
		if (status != PANGEA_SCRIPT_OK)
		{
			if (nativeApplied && object->ops && object->ops->setActive)
				(void)object->ops->setActive(object->nativeObject, !active);
			char lifecycleError[PANGEA_SCRIPT_ERROR_CAPACITY];
			snprintf(lifecycleError, sizeof(lifecycleError), "%s", PangeaScript_GetLastError());
			return finish_object_command("pangea.object.setActive", handle, false, status, lifecycleError);
		}
		return finish_object_command("pangea.object.setActive", handle, true, PANGEA_SCRIPT_RUNTIME_ERROR, "");
	}
	object->enabled = active;
	if (!active && gBackend)
		PangeaScriptBackend_ClearObjectState(gBackend, handle);
	return finish_object_command("pangea.object.setActive", handle, true, PANGEA_SCRIPT_RUNTIME_ERROR, "");
}

bool PangeaScript_ObjectIsScriptControlled(PangeaScriptObjectHandle handle)
{
	RegisteredObject* object=resolve_registered_object(handle);
	return object && object->scriptControlled;
}

bool PangeaScript_SetObjectScriptControlled(PangeaScriptObjectHandle handle, bool controlled)
{
	const char* command="pangea.object.setScriptControlled";
	if (reject_networked_execution()!=PANGEA_SCRIPT_OK) return false;
	RegisteredObject* object=resolve_registered_object(handle);
	if (!object) return finish_object_command(command,handle,false,PANGEA_SCRIPT_BAD_ARGUMENT,"Object handle is unknown or stale");
	if (object->controlToken) return finish_object_command(command,handle,false,PANGEA_SCRIPT_INCOMPATIBLE_ITEM,"Object control is leased; release its token first");
	if (object->capabilityLevel<PANGEA_SCRIPT_CAPABILITY_FULL)
		return finish_object_command(command,handle,false,PANGEA_SCRIPT_RUNTIME_ERROR,"Object lacks controller ownership capability");
	if (object->attached && !controlled) return finish_object_command(command,handle,false,PANGEA_SCRIPT_RUNTIME_ERROR,"Detach the object before restoring native control");
	object->scriptControlled=controlled;
	return finish_object_command(command,handle,true,PANGEA_SCRIPT_RUNTIME_ERROR,"");
}

static bool set_object_combat_value(PangeaScriptObjectHandle handle, float value, bool health)
{
	const char* command=health ? "pangea.object.setHealth" : "pangea.object.setDamage";
	if (reject_networked_execution()!=PANGEA_SCRIPT_OK) return false;
	RegisteredObject* object=resolve_object(handle);
	if (!object || !isfinite(value) || value<0)
		return finish_object_command(command,handle,false,PANGEA_SCRIPT_BAD_ARGUMENT,"A live object and finite nonnegative value are required");
	if (object->capabilityLevel<PANGEA_SCRIPT_CAPABILITY_FULL || !object->ops)
		return finish_object_command(command,handle,false,PANGEA_SCRIPT_RUNTIME_ERROR,"Object lacks combat mutation capability");
	bool (*setter)(void*,float)=health ? object->ops->setHealth : object->ops->setDamage;
	if (!setter) return finish_object_command(command,handle,false,PANGEA_SCRIPT_INCOMPATIBLE_ITEM,"Object does not support this combat field");
	bool applied = setter(object->nativeObject,value);
	if (applied && health && value > 0)
	{
		object->dead = false;
		object->deathNotified = false;
	}
	return finish_object_command(command,handle,applied,PANGEA_SCRIPT_RUNTIME_ERROR,"Native object rejected combat mutation");
}

bool PangeaScript_SetObjectHealth(PangeaScriptObjectHandle handle, float health) { return set_object_combat_value(handle,health,true); }
bool PangeaScript_SetObjectDamage(PangeaScriptObjectHandle handle, float damage) { return set_object_combat_value(handle,damage,false); }

bool PangeaScript_SetObjectOpacity(PangeaScriptObjectHandle handle, float opacity)
{
	const char* command = "pangea.object.setOpacity";
	if (reject_networked_execution() != PANGEA_SCRIPT_OK) return false;
	RegisteredObject* object = resolve_object(handle);
	if (!object || !isfinite(opacity) || opacity < 0 || opacity > 1)
		return finish_object_command(command, handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "A live object and opacity in 0..1 are required");
	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_FULL || !object->ops || !object->ops->setOpacity)
		return finish_object_command(command, handle, false, PANGEA_SCRIPT_INCOMPATIBLE_ITEM, "Object does not support opacity mutation");
	return finish_object_command(command, handle, object->ops->setOpacity(object->nativeObject, opacity), PANGEA_SCRIPT_RUNTIME_ERROR, "Native object rejected opacity mutation");
}

#include "pangea_script_object_services.inc"

bool PangeaScript_GetInput(int playerNum, PangeaScriptInputSnapshot* output)
{
	if (!output || playerNum<0 || !gGameInfo.gameplay || !gGameInfo.gameplay->getInput) return false;
	*output=(PangeaScriptInputSnapshot){0};
	if (!gGameInfo.gameplay->getInput(playerNum,output) || output->actionCount<0 || output->actionCount>PANGEA_SCRIPT_INPUT_ACTIONS) return false;
	if (!isfinite(output->moveX) || !isfinite(output->moveY) || !isfinite(output->lookX) || !isfinite(output->lookY)) return false;
	if (output->hasAim && !is_finite_vector(&output->aim)) return false;
	for (int i=0; i<output->actionCount; i++)
	{
		if (!output->actions[i].name || !output->actions[i].name[0] || strlen(output->actions[i].name)>63) return false;
		for (int j=0; j<i; j++) if (!strcmp(output->actions[i].name,output->actions[j].name)) return false;
	}
	return true;
}

bool PangeaScript_SampleTerrain(float x, float z, PangeaScriptTerrainSample* output)
{
	if (!output || !isfinite(x) || !isfinite(z) || !gGameInfo.gameplay || !gGameInfo.gameplay->sampleTerrain) return false;
	*output=(PangeaScriptTerrainSample){0};
	PangeaNativeMeasurement cost = PangeaScript_BeginNativeCost(PANGEA_NATIVE_TERRAIN);
	bool sampled = gGameInfo.gameplay->sampleTerrain(x,z,output);
	PangeaNativeCosts_End(cost);
	return sampled && isfinite(output->height) && is_finite_vector(&output->normal) &&
		(!output->hasWater || isfinite(output->waterHeight));
}

bool PangeaScript_SampleTile(float x, float y, PangeaScriptTileSample* output)
{
	if (!output || !isfinite(x) || !isfinite(y) || !gGameInfo.gameplay || !gGameInfo.gameplay->sampleTile) return false;
	*output=(PangeaScriptTileSample){0};
	PangeaNativeMeasurement cost = PangeaScript_BeginNativeCost(PANGEA_NATIVE_TILE);
	bool sampled = gGameInfo.gameplay->sampleTile(x,y,output);
	PangeaNativeCosts_End(cost);
	return sampled;
}

PangeaNativeMeasurement PangeaScript_BeginNativeCost(PangeaNativeOperation operation)
{
	PangeaScriptObjectHandle owner = {0};
	PangeaScriptBackend_GetCallbackOwner(gBackend, &owner);
	return PangeaNativeCosts_Begin(operation, PangeaScriptBackend_GetCallbackSource(gBackend), owner);
}

const PangeaScriptGameplayOps* PangeaScript_GetGameplayOps(void) { return gGameInfo.gameplay; }

#include "pangea_player_operations.inc"

PangeaScriptStatus PangeaScript_OverlapBoxResult(const PangeaScriptBounds* bounds, const char* category, PangeaScriptObjectHandle* results, int capacity, int* count)
{
	const PangeaScriptGameplayOps* ops=gGameInfo.gameplay;
	if (!bounds || !category || !results || !count || capacity<1 || capacity>PANGEA_SCRIPT_OBJECT_CAPACITY+1) return PANGEA_SCRIPT_BAD_ARGUMENT;
	*count=0;
	if (!is_finite_vector(&bounds->min) || !is_finite_vector(&bounds->max) || bounds->min.x>bounds->max.x || bounds->min.y>bounds->max.y || bounds->min.z>bounds->max.z) return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (!ops || !ops->overlapBox) return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	unsigned int mask=0;
	for (int i=0; ops->collisionCategories && i<ops->collisionCategoryCount; i++)
		if (ops->collisionCategories[i].name && !strcmp(category,ops->collisionCategories[i].name)) mask=ops->collisionCategories[i].mask;
	if (!mask) return PANGEA_SCRIPT_BAD_ARGUMENT;
	PangeaNativeMeasurement cost = PangeaScript_BeginNativeCost(PANGEA_NATIVE_OVERLAP);
	bool complete = ops->overlapBox(bounds,mask,results,capacity,count);
	PangeaNativeCosts_End(cost);
	if (!complete || *count<0 || *count>capacity) { *count=0; return PANGEA_SCRIPT_RUNTIME_ERROR; }
	for (int i=0; i<*count; i++) if (!PangeaScript_ObjectExists(results[i])) { *count=0; return PANGEA_SCRIPT_RUNTIME_ERROR; }
	return PANGEA_SCRIPT_OK;
}

bool PangeaScript_OverlapBox(const PangeaScriptBounds* bounds, const char* category, PangeaScriptObjectHandle* results, int capacity, int* count)
{
	return PangeaScript_OverlapBoxResult(bounds,category,results,capacity,count)==PANGEA_SCRIPT_OK;
}

static const PangeaScriptStateField* find_state_field(const char* key)
{
	const PangeaScriptGameplayOps* ops=gGameInfo.gameplay;
	if (!key || !ops || !ops->stateFields) return NULL;
	for (int i=0; i<ops->stateFieldCount; i++) if (ops->stateFields[i].key && !strcmp(key,ops->stateFields[i].key)) return &ops->stateFields[i];
	return NULL;
}

bool PangeaScript_GetState(int playerNum, const char* key, PangeaScriptStateValue* output)
{
	const PangeaScriptStateField* field=find_state_field(key);
	if (!field || playerNum<0 || !output || !gGameInfo.gameplay->getState) return false;
	*output=(PangeaScriptStateValue){.type=field->type};
	if (!gGameInfo.gameplay->getState(playerNum,key,output) || output->type!=field->type) return false;
	return output->type==PANGEA_SCRIPT_STATE_BOOLEAN || (output->type==PANGEA_SCRIPT_STATE_NUMBER && isfinite(output->number));
}

PangeaScriptStatus PangeaScript_SetState(int playerNum, const char* key, const PangeaScriptStateValue* value)
{
	PangeaScriptStatus status=reject_networked_execution();
	const PangeaScriptStateField* field=find_state_field(key);
	if (status==PANGEA_SCRIPT_OK && (!field || !field->writable || !gGameInfo.gameplay->setState)) status=PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	if (status==PANGEA_SCRIPT_OK && (!value || playerNum<0 || value->type!=field->type)) status=PANGEA_SCRIPT_BAD_ARGUMENT;
	if (status==PANGEA_SCRIPT_OK && value->type==PANGEA_SCRIPT_STATE_NUMBER &&
		(!isfinite(value->number) || value->number<field->min || value->number>field->max)) status=PANGEA_SCRIPT_BAD_ARGUMENT;
	if (status==PANGEA_SCRIPT_OK) status=gGameInfo.gameplay->setState(playerNum,key,value);
	set_error(status,status==PANGEA_SCRIPT_OK ? "" : "Gameplay state is unavailable, read-only, or outside its valid domain");
	PangeaScript_RecordCommandWithMessage("pangea.player.setState",(PangeaScriptObjectHandle){0},status,gLastError);
	return status;
}

PangeaScriptStatus PangeaScript_Complete(int playerNum, bool success)
{
	PangeaScriptStatus status=reject_networked_execution();
	if (status==PANGEA_SCRIPT_OK && playerNum<0) status=PANGEA_SCRIPT_BAD_ARGUMENT;
	if (status==PANGEA_SCRIPT_OK && (!gGameInfo.gameplay || !gGameInfo.gameplay->complete)) status=PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	if (status==PANGEA_SCRIPT_OK) status=gGameInfo.gameplay->complete(playerNum,success);
	set_error(status,status==PANGEA_SCRIPT_OK ? "" : "Requested completion outcome is unsupported in this game mode");
	PangeaScript_RecordCommandWithMessage("pangea.level.complete",(PangeaScriptObjectHandle){0},status,gLastError);
	return status;
}

bool PangeaScript_RulesAreScriptControlled(void) { return gRulesScriptControlled; }

PangeaScriptStatus PangeaScript_SetRulesScriptControlled(bool controlled)
{
	PangeaScriptStatus status=reject_networked_execution();
	if (status==PANGEA_SCRIPT_OK && !gInitialized) status=PANGEA_SCRIPT_NOT_ENABLED;
	if (status==PANGEA_SCRIPT_OK) gRulesScriptControlled=controlled;
	if (status==PANGEA_SCRIPT_OK) set_error(status,"");
	else if (status==PANGEA_SCRIPT_NOT_ENABLED) set_error(status,"Scripting host is not initialized");
	PangeaScript_RecordCommandWithMessage("pangea.level.setRulesControlled",(PangeaScriptObjectHandle){0},status,gLastError);
	return status;
}

bool PangeaScript_GetJointPosition(PangeaScriptObjectHandle handle, int joint, PangeaScriptVector3* output)
{
	RegisteredObject* object=resolve_object(handle);
	return object && joint>=0 && output && object->ops && object->ops->getJointPosition &&
		object->ops->getJointPosition(object->nativeObject,joint,output) && is_finite_vector(output);
}

bool PangeaScript_AttachObject(PangeaScriptObjectHandle child, PangeaScriptObjectHandle parent, int joint, const PangeaScriptVector3* offset)
{
	const char* command="pangea.object.attach";
	if (reject_networked_execution()!=PANGEA_SCRIPT_OK) return false;
	RegisteredObject* object=resolve_registered_object(child);
	RegisteredObject* parentObject=resolve_object(parent);
	if (!object || !parentObject || same_object_handle(child,parent) || joint< -1 || !is_finite_vector(offset))
		return finish_object_command(command,child,false,PANGEA_SCRIPT_BAD_ARGUMENT,"Attachment requires live distinct handles, a valid joint and finite offset");
	if (object->capabilityLevel<PANGEA_SCRIPT_CAPABILITY_FULL || !object->ops || !object->ops->setPosition)
		return finish_object_command(command,child,false,PANGEA_SCRIPT_INCOMPATIBLE_ITEM,"Child does not support attachment position ownership");
	PangeaScriptVector3 position;
	bool positioned=joint>=0 ? PangeaScript_GetJointPosition(parent,joint,&position) : PangeaScript_GetObjectPosition(parent,&position);
	if (!positioned)
		return finish_object_command(command,child,false,PANGEA_SCRIPT_INCOMPATIBLE_ITEM,"Parent joint is unavailable");
	position.x+=offset->x; position.y+=offset->y; position.z+=offset->z;
	if (!is_finite_vector(&position)) return finish_object_command(command,child,false,PANGEA_SCRIPT_BAD_ARGUMENT,"Attachment coordinates exceed the supported range");
	for (int i=0; parentObject; i++)
	{
		if (i>=63) return finish_object_command(command,child,false,PANGEA_SCRIPT_BAD_ARGUMENT,"Attachment chains are limited to 64 objects");
		if (parentObject->attached && same_object_handle(parentObject->attachmentParent,child)) return finish_object_command(command,child,false,PANGEA_SCRIPT_BAD_ARGUMENT,"Attachments cannot form a cycle");
		parentObject=parentObject->attached ? resolve_registered_object(parentObject->attachmentParent) : NULL;
	}
	if (object->controlToken) return finish_object_command(command,child,false,PANGEA_SCRIPT_INCOMPATIBLE_ITEM,"Release the object's control lease before attaching it");
	if (!object->attached) object->attachmentOriginalControl=object->scriptControlled;
	object->attached=true; object->scriptControlled=true;
	object->attachmentParent=parent; object->attachmentJoint=joint; object->attachmentOffset=*offset;
	return finish_object_command(command,child,true,PANGEA_SCRIPT_RUNTIME_ERROR,"");
}

bool PangeaScript_DetachObject(PangeaScriptObjectHandle handle)
{
	if (reject_networked_execution()!=PANGEA_SCRIPT_OK) return false;
	RegisteredObject* object=resolve_registered_object(handle);
	if (!object) return finish_object_command("pangea.object.detach",handle,false,PANGEA_SCRIPT_BAD_ARGUMENT,"Object handle is unknown or stale");
	if (object->attached) object->scriptControlled=object->attachmentOriginalControl;
	object->attached=false;
	object->attachmentParent=(PangeaScriptObjectHandle){0};
	return finish_object_command("pangea.object.detach",handle,true,PANGEA_SCRIPT_RUNTIME_ERROR,"");
}

static bool sync_attachment(RegisteredObject* object, int depth)
{
	if (!object->attached || !object->enabled) return true;
	RegisteredObject* parent=resolve_object(object->attachmentParent);
	if (!parent || depth>=64)
	{
		object->attached=false; object->scriptControlled=object->attachmentOriginalControl; return false;
	}
	if (!sync_attachment(parent,depth+1)) return false;
	PangeaScriptVector3 position;
	bool positioned=object->attachmentJoint<0 ? PangeaScript_GetObjectPosition(object->attachmentParent,&position) :
		PangeaScript_GetJointPosition(object->attachmentParent,object->attachmentJoint,&position);
	if (!positioned)
	{
		object->attached=false; object->scriptControlled=object->attachmentOriginalControl; return false;
	}
	position.x+=object->attachmentOffset.x; position.y+=object->attachmentOffset.y; position.z+=object->attachmentOffset.z;
	if (is_finite_vector(&position) && object->ops->setPosition(object->nativeObject,&position)) return true;
	object->attached=false; object->scriptControlled=object->attachmentOriginalControl; return false;
}

bool PangeaScript_GetObjectBounds(PangeaScriptObjectHandle handle, PangeaScriptBounds* output)
{
	RegisteredObject* object=resolve_object(handle);
	if (!object || !output || !object->ops || !object->ops->getBounds || object->capabilityLevel<PANGEA_SCRIPT_CAPABILITY_READ_ONLY) return false;
	return object->ops->getBounds(object->nativeObject,output) && is_finite_vector(&output->min) && is_finite_vector(&output->max) &&
		output->min.x<=output->max.x && output->min.y<=output->max.y && output->min.z<=output->max.z;
}

static PangeaScriptStatus plan_kinematic_move(PangeaScriptObjectHandle handle, const PangeaScriptVector3* delta, const char* category, PangeaScriptKinematicResult* output)
{
	RegisteredObject* object=resolve_object(handle); PangeaScriptBounds bounds;
	if (!object || !output || !category || !is_finite_vector(delta)) return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (!object->scriptControlled || object->attached || object->capabilityLevel<PANGEA_SCRIPT_CAPABILITY_FULL || !object->ops || !object->ops->setPosition) return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	*output=(PangeaScriptKinematicResult){0};
	if (!PangeaScript_GetObjectBounds(handle,&bounds) || !PangeaScript_GetObjectPosition(handle,&output->position)) return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	PangeaScriptVector3 remaining=*delta;
	for (int pass=0; pass<3; pass++)
	{
		PangeaScriptCollisionHit hit;
		PangeaScriptStatus status=PangeaScript_SweepBoxResult(&bounds,&remaining,category,handle,&hit);
		if (status!=PANGEA_SCRIPT_OK) return status;
		float fraction=hit.surface ? hit.fraction : 1;
		float length=sqrtf(remaining.x*remaining.x+remaining.y*remaining.y+remaining.z*remaining.z);
		if (!isfinite(length)) return PANGEA_SCRIPT_BAD_ARGUMENT;
		float travel=hit.surface && length>0 ? fmaxf(0,fraction-.001f/length) : fraction;
		PangeaScriptVector3 moved={remaining.x*travel,remaining.y*travel,remaining.z*travel};
		output->position.x+=moved.x; output->position.y+=moved.y; output->position.z+=moved.z;
		bounds.min.x+=moved.x; bounds.min.y+=moved.y; bounds.min.z+=moved.z;
		bounds.max.x+=moved.x; bounds.max.y+=moved.y; bounds.max.z+=moved.z;
		if (!hit.surface) break;
		output->contacts[output->contactCount++]=hit;
		remaining.x*=1-fraction; remaining.y*=1-fraction; remaining.z*=1-fraction;
		float inward=remaining.x*hit.normal.x+remaining.y*hit.normal.y+remaining.z*hit.normal.z;
		if (inward>=0) break;
		remaining.x-=inward*hit.normal.x; remaining.y-=inward*hit.normal.y; remaining.z-=inward*hit.normal.z;
	}
	if (!is_finite_vector(&output->position)) return PANGEA_SCRIPT_BAD_ARGUMENT;
	return object->ops->setPosition(object->nativeObject,&output->position) ? PANGEA_SCRIPT_OK : PANGEA_SCRIPT_RUNTIME_ERROR;
}

PangeaScriptStatus PangeaScript_MoveKinematic(PangeaScriptObjectHandle handle, const PangeaScriptVector3* delta, const char* category, PangeaScriptKinematicResult* output)
{
	PangeaScriptVector3 before = {0};
	(void)PangeaScript_GetObjectPosition(handle, &before);
	PangeaScriptStatus status=reject_networked_execution();
	if (status==PANGEA_SCRIPT_OK) status=plan_kinematic_move(handle,delta,category,output);
	RegisteredObject* object = resolve_registered_object(handle);
	if (status == PANGEA_SCRIPT_OK && object && object->ops && object->ops->setVelocity &&
		gHasCurrentCallbackFrame && gCurrentCallbackFrame.deltaSeconds > 0)
	{
		float seconds = gCurrentCallbackFrame.deltaSeconds;
		object->kinematicDelta.x+=output->position.x-before.x;
		object->kinematicDelta.y+=output->position.y-before.y;
		object->kinematicDelta.z+=output->position.z-before.z;
		PangeaScriptVector3 velocity = {object->kinematicDelta.x/seconds,
			object->kinematicDelta.y/seconds, object->kinematicDelta.z/seconds};
		(void)object->ops->setVelocity(object->nativeObject, &velocity);
		object->kinematicVelocity = true;
	}
	set_error(status,status==PANGEA_SCRIPT_OK ? "" : "Kinematic movement requires script ownership, valid bounds and a complete collision query");
	PangeaScript_RecordCommandWithMessage("pangea.object.moveKinematic",handle,status,gLastError);
	return status;
}

void PangeaScript_UpdateAttachments(void)
{
	for (int i=0; i<PANGEA_SCRIPT_MAX_OBJECTS; i++)
		if (gRegisteredObjects[i].active && gRegisteredObjects[i].attached) (void)sync_attachment(&gRegisteredObjects[i],0);
}

bool PangeaScript_DeleteObject(PangeaScriptObjectHandle handle)
{
	RegisteredObject* object = resolve_registered_object(handle);
	if (!object)
		return finish_object_command("pangea.object.delete", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Object handle is unknown or stale");
	const char* category=PangeaScript_GetObjectCategory(handle);
	if (category && !strcmp(category,"player"))
		return finish_object_command("pangea.object.delete",handle,false,PANGEA_SCRIPT_INCOMPATIBLE_ITEM,"Native player bodies require a game-specific despawn operation");
	if (!object->ops || !object->ops->deleteObject)
		return finish_object_command("pangea.object.delete", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Object does not support deletion commands");

	if (object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_FULL)
		return finish_object_command("pangea.object.delete", handle, false, PANGEA_SCRIPT_RUNTIME_ERROR, "Permission denied: object lacks deletion/cleanup-safe capability level");

	if (!object->destroying && gBackend && gScriptLoaded)
	{
		const PangeaScriptFrameContext destroyFrame = gHasCurrentCallbackFrame
			? gCurrentCallbackFrame
			: (gHasLastFrameContext ? gLastFrameContext : (PangeaScriptFrameContext){0});
		(void) PangeaScript_CallObjectEvent(handle, &destroyFrame, "destroy");
		object = resolve_registered_object(handle);
		if (!object)
		{
			set_error(PANGEA_SCRIPT_OK, "");
			return true;
		}
	}

	observe_object_death(handle,object);
	if (!object->removalReason) object->removalReason=gRemovalReason ? gRemovalReason : object->deathNotified ? "killed" : "script-deleted";
	bool deleted = object->ops->deleteObject(object->nativeObject);
	if (deleted && resolve_registered_object(handle) == object)
	{
		queue_object_notice(handle, false, object->removalReason);
		cleanup_owned_children(handle);
		release_scripted_object_state(object);
		if (gBackend)
			PangeaScriptBackend_ClearObjectState(gBackend, handle);
		clear_trigger_contacts_for_handle(handle);
		clear_registered_object(object);
	}
	return finish_object_command("pangea.object.delete", handle, deleted, PANGEA_SCRIPT_RUNTIME_ERROR, "Native object rejected the deletion command");
}

PangeaScriptStatus PangeaScript_RegisterNativeItems(const PangeaScriptNativeItem* items, int count)
{
	if (count > PANGEA_SCRIPT_MAX_NATIVE_ITEMS)
	{
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Native item catalog exceeds the runtime capacity");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (count < 0 || (count > 0 && !items))
	{
		char message[128];
		snprintf(message, sizeof(message), "Native item registration count %d must fit 0..%d and include its records", count, PANGEA_SCRIPT_MAX_NATIVE_ITEMS);
		set_error(PANGEA_SCRIPT_BAD_ARGUMENT, message);
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}

	for (int i = 0; i < count; i++)
	{
		if (items[i].modelRequirementCount<0 || items[i].modelRequirementCount>PANGEA_SCRIPT_MAX_NATIVE_MODEL_REQUIREMENTS ||
			(items[i].modelRequirementCount>0 && !items[i].modelRequirements))
		{
			set_error(PANGEA_SCRIPT_BAD_ARGUMENT,"Native model requirements must provide at most 16 ranges");
			return PANGEA_SCRIPT_BAD_ARGUMENT;
		}
		for (int j=0;j<items[i].modelRequirementCount;j++)
		{
			const PangeaScriptNativeModelRequirement* model=&items[i].modelRequirements[j];
			if (model->group<0 || model->firstType<0 || model->lastType<model->firstType || model->lastType-model->firstType>512)
			{
				set_error(PANGEA_SCRIPT_BAD_ARGUMENT,"Native model requirement ranges must be nonnegative, ordered and bounded to 513 models");
				return PANGEA_SCRIPT_BAD_ARGUMENT;
			}
		}
		if (!items[i].id || !items[i].id[0] || !items[i].category || !items[i].category[0] ||
			!items[i].dependencySummary || !items[i].dependencySummary[0] || items[i].nativeType < 0)
		{
			set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Native item registration requires an ID, category, dependency summary, and non-negative type");
			return PANGEA_SCRIPT_BAD_ARGUMENT;
		}
		for (int previous = 0; previous < i; previous++)
		{
			if (strcmp(items[previous].id, items[i].id) == 0)
			{
				set_error(PANGEA_SCRIPT_CONFIG_ERROR, "Native item registration contains duplicate IDs");
				return PANGEA_SCRIPT_CONFIG_ERROR;
			}
		}
		if (!copy_string(gPendingNativeItemStrings[i].id, sizeof(gPendingNativeItemStrings[i].id), items[i].id) ||
			!copy_string(gPendingNativeItemStrings[i].category, sizeof(gPendingNativeItemStrings[i].category), items[i].category) ||
			!copy_string(gPendingNativeItemStrings[i].dependencySummary, sizeof(gPendingNativeItemStrings[i].dependencySummary), items[i].dependencySummary))
		{
			set_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Native item registration contains a string that is too long");
			return PANGEA_SCRIPT_BAD_ARGUMENT;
		}
	}

	memset(gNativeItems, 0, sizeof(gNativeItems));
	memset(gNativeItemStrings, 0, sizeof(gNativeItemStrings));
	for (int i = 0; i < count; i++)
	{
		gNativeItemStrings[i] = gPendingNativeItemStrings[i];
		if (items[i].actorRequirements)
			gNativeActorRequirements[i] = *items[i].actorRequirements;
		if (items[i].modelRequirementCount>0)
			memcpy(gNativeModelRequirements[i],items[i].modelRequirements,sizeof(PangeaScriptNativeModelRequirement)*items[i].modelRequirementCount);
		gNativeItems[i] = (PangeaScriptNativeItem){
			.id = gNativeItemStrings[i].id,
			.nativeType = items[i].nativeType,
			.category = gNativeItemStrings[i].category,
			.dependencySummary = gNativeItemStrings[i].dependencySummary,
			.actorRequirements = items[i].actorRequirements ? &gNativeActorRequirements[i] : NULL,
			.modelRequirements = items[i].modelRequirementCount>0 ? gNativeModelRequirements[i] : NULL,
			.modelRequirementCount = items[i].modelRequirementCount,
		};
	}
	gNativeItemCount = count;
	set_error(PANGEA_SCRIPT_OK, "");
	return PANGEA_SCRIPT_OK;
}

int PangeaScript_GetNativeItemCount(void)
{
	return gNativeItemCount;
}

const PangeaScriptNativeItem* PangeaScript_GetNativeItem(int index)
{
	if (index < 0 || index >= gNativeItemCount)
		return NULL;
	return &gNativeItems[index];
}

int PangeaScript_GetCommandDescriptorCount(void)
{
	return (int)(sizeof(gCommandDescriptors) / sizeof(gCommandDescriptors[0]));
}

const PangeaScriptCommandDescriptor* PangeaScript_GetCommandDescriptor(int index)
{
	if (index < 0 || index >= PangeaScript_GetCommandDescriptorCount())
		return NULL;
	return &gCommandDescriptors[index];
}

int PangeaScript_GetEventDescriptorCount(void)
{
	return (int)(sizeof(gEventDescriptors) / sizeof(gEventDescriptors[0]));
}

const PangeaScriptEventDescriptor* PangeaScript_GetEventDescriptor(int index)
{
	if (index < 0 || index >= PangeaScript_GetEventDescriptorCount())
		return NULL;
	return &gEventDescriptors[index];
}

int PangeaScript_GetObjectEventDescriptorCount(void)
{
	return (int)(sizeof(gObjectEventDescriptors) / sizeof(gObjectEventDescriptors[0]));
}

const PangeaScriptObjectEventDescriptor* PangeaScript_GetObjectEventDescriptor(int index)
{
	if (index < 0 || index >= PangeaScript_GetObjectEventDescriptorCount())
		return NULL;
	return &gObjectEventDescriptors[index];
}

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
void PangeaScript_ResetLifecycleTrace(void)
{
	PangeaScriptTrace_ResetLifecycle();
	gLastFrameContext = (PangeaScriptFrameContext){0};
	gHasLastFrameContext = false;
}

PangeaScriptStatus PangeaScript_CompareLifecycleTrace(
	const PangeaScriptLifecycleTrace* expectedTrace,
	const PangeaScriptLifecycleTraceEntry* expectedEntries,
	uint32_t expectedEntryCount,
	PangeaScriptLifecycleTraceComparison* outComparison)
{
	PangeaScriptStatus status = PangeaScriptTrace_CompareLifecycle(
		expectedTrace, expectedEntries, expectedEntryCount, false, outComparison);
	if (status != PANGEA_SCRIPT_OK)
	{
		set_diagnostic_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Lifecycle trace comparison received invalid bounded entries");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}

	set_error(PANGEA_SCRIPT_OK, "");
	return PANGEA_SCRIPT_OK;
}

PangeaScriptStatus PangeaScript_CompareNormalizedLifecycleTrace(
	const PangeaScriptLifecycleTrace* expectedTrace,
	const PangeaScriptLifecycleTraceEntry* expectedEntries,
	uint32_t expectedEntryCount,
	PangeaScriptLifecycleTraceComparison* outComparison)
{
	PangeaScriptStatus status = PangeaScriptTrace_CompareLifecycle(
		expectedTrace, expectedEntries, expectedEntryCount, true, outComparison);
	if (status != PANGEA_SCRIPT_OK)
	{
		set_diagnostic_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Normalized lifecycle trace comparison received invalid bounded entries");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}

	set_error(PANGEA_SCRIPT_OK, "");
	return PANGEA_SCRIPT_OK;
}

PangeaScriptStatus PangeaScript_CompareCommandTrace(
	const PangeaScriptCommandTrace* expectedTrace,
	const PangeaScriptCommandTraceEntry* expectedEntries,
	uint32_t expectedEntryCount,
	PangeaScriptCommandTraceComparison* outComparison)
{
	PangeaScriptStatus status = PangeaScriptTrace_CompareCommand(
		expectedTrace, expectedEntries, expectedEntryCount, outComparison);
	if (status != PANGEA_SCRIPT_OK)
	{
		set_diagnostic_error(PANGEA_SCRIPT_BAD_ARGUMENT, "Command trace comparison received invalid bounded entries");
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	}

	set_error(PANGEA_SCRIPT_OK, "");
	return PANGEA_SCRIPT_OK;
}

int PangeaScript_ResolveNativeItemType(const char* id)
{
	char* end = NULL;
	long type;
	if (!id || !id[0])
		return -1;
	errno = 0;
	type = strtol(id, &end, 10);
	if (errno == 0 && end && end != id && *end == '\0' && type >= 0 && type <= INT_MAX)
		return (int) type;
	for (int i = 0; i < gNativeItemCount; i++)
		if (gNativeItems[i].id && strcmp(gNativeItems[i].id, id) == 0)
			return gNativeItems[i].nativeType;
	return -1;
}

static PangeaScriptStatus reject_native_spawn(PangeaScriptStatus status, const char* message)
{
	gLastStatus = status;
	snprintf(gLastError, sizeof(gLastError), "%s", message);
	return status;
}

PangeaScriptStatus PangeaScript_SpawnNative(const char* id, float x, float y, float z, const int params[4], PangeaScriptObjectHandle* outHandle)
{
	if (gRetiringRuntime)
	{
		if (outHandle) *outHandle = (PangeaScriptObjectHandle){0};
		set_error(PANGEA_SCRIPT_INCOMPATIBLE_ITEM, "Cannot spawn objects while retiring the committed script runtime");
		return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	}
	if (!id || !id[0])
		return reject_native_spawn(PANGEA_SCRIPT_BAD_ARGUMENT, "Native item ID is required");
	if (!isfinite(x) || !isfinite(y) || !isfinite(z))
		return reject_native_spawn(PANGEA_SCRIPT_BAD_ARGUMENT, "Native item position must contain finite coordinates");
	if (!params)
		return reject_native_spawn(PANGEA_SCRIPT_BAD_ARGUMENT, "Native item parameters are required");
	for (int i = 0; i < 4; i++)
	{
		if (params[i] < 0 || params[i] > 255)
			return reject_native_spawn(PANGEA_SCRIPT_BAD_ARGUMENT, "Native item parameters must be in the byte range 0-255");
	}

	if (gGameInfo.spawnNative)
	{
		if (outHandle)
			*outHandle = (PangeaScriptObjectHandle){0};
		PangeaScriptObjectHandle costOwner = {0};
		PangeaScriptBackend_GetCallbackOwner(gBackend, &costOwner);
		PangeaNativeMeasurement cost = PangeaNativeCosts_Begin(PANGEA_NATIVE_SPAWN, PangeaScriptBackend_GetCallbackSource(gBackend), costOwner);
		PangeaScriptStatus status = gGameInfo.spawnNative(id, x, y, z, params, outHandle);
		PangeaNativeCosts_End(cost);
		if (status == PANGEA_SCRIPT_OK)
		{
			RegisteredObject* object = outHandle ? resolve_registered_object(*outHandle) : NULL;
			if (object) object->scriptCreated = true;
			if (outHandle) assign_spawned_object_owner(*outHandle);
			set_error(status, "");
		}
		else if (status == PANGEA_SCRIPT_INCOMPATIBLE_ITEM)
		{
			char message[256];
			snprintf(message, sizeof(message), "Native item '%s' has no initializer or its required level assets are unavailable", id);
			return reject_native_spawn(status, message);
		}
		else if (status == PANGEA_SCRIPT_BAD_ARGUMENT)
			return reject_native_spawn(status, "Native item ID, position, or parameters are invalid");
		else
			set_error(status, "Native item initializer failed or synthetic item capacity is exhausted");
		return status;
	}

	for (int i = 0; i < gNativeItemCount; i++)
	{
		if (gNativeItems[i].id && strcmp(gNativeItems[i].id, id) == 0)
		{
			set_error(PANGEA_SCRIPT_RUNTIME_ERROR, "The game adapter did not provide a native spawn callback");
			return PANGEA_SCRIPT_RUNTIME_ERROR;
		}
	}

	return reject_native_spawn(PANGEA_SCRIPT_INCOMPATIBLE_ITEM, "The native item ID is not registered for this game");
}

void PangeaScript_Log(PangeaScriptLogLevel level, const char* source, const char* message)
{
	const char* levelStr = "INFO";
	FILE* out = stdout;
	if (level == PANGEA_LOG_WARN)
	{
		levelStr = "WARNING";
		out = stderr;
	}
	else if (level == PANGEA_LOG_ERROR)
	{
		levelStr = "ERROR";
		out = stderr;
	}

	fprintf(out, "[PangeaScript %s] [%s] %s\n", levelStr, source ? source : "Native", message ? message : "");
	fflush(out);
}

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
EMSCRIPTEN_KEEPALIVE
void PangeaScript_LogJS(int level, const char* message)
{
	PangeaScript_Log((PangeaScriptLogLevel)level, "Web", message);
}
#endif

void PangeaScript_GetStatusInfo(PangeaScriptStatusInfo* outInfo)
{
	if (!outInfo)
		return;

	outInfo->enabled = gInitialized;
	outInfo->configLoaded = gConfigLoaded;
	outInfo->bundleLoaded = gScriptLoaded;
	snprintf(outInfo->activeScriptPath, sizeof(outInfo->activeScriptPath), "%s", gActiveScriptPath);
	snprintf(outInfo->lastError, sizeof(outInfo->lastError), "%s", gLastError[0] ? gLastError : gLastRuntimeError);
	outInfo->errorCount = gErrorCount;
	outInfo->commandRejections = gCommandRejectionCount;
	outInfo->callbackFailures = gCallbackFailureCount;
	outInfo->budgetExceededCount = gBudgetExceededCount;
	outInfo->hooksCalledCount = gHooksCalledCount;
	outInfo->scriptsDisabled = gScriptsDisabled;
}

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
bool PangeaScript_GetStatusEnabled(void) { return gInitialized; }

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
bool PangeaScript_GetStatusConfigLoaded(void) { return gConfigLoaded; }

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
bool PangeaScript_GetStatusBundleLoaded(void) { return gScriptLoaded; }

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
const char* PangeaScript_GetStatusActiveScriptPath(void) { return gActiveScriptPath; }

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
const char* PangeaScript_GetStatusLastError(void) { return gLastRuntimeError; }

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
int PangeaScript_GetStatusErrorCount(void) { return gErrorCount; }

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
int PangeaScript_GetStatusBudgetExceededCount(void) { return gBudgetExceededCount; }

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
int PangeaScript_GetStatusHooksCalledCount(void) { return gHooksCalledCount; }

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
bool PangeaScript_GetStatusScriptsDisabled(void) { return gScriptsDisabled; }

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
uint32_t PangeaScript_GetRuntimeFingerprint(void) { return gRuntimeFingerprint; }

#include "pangea_script_inspector.inc"

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
bool PangeaScript_GetObjectPositionJS(int id, uint32_t generation, float* outX, float* outY, float* outZ)
{
	PangeaScriptObjectHandle handle = { id, generation };
	PangeaScriptVector3 pos;
	if (PangeaScript_GetObjectPosition(handle, &pos))
	{
		*outX = pos.x;
		*outY = pos.y;
		*outZ = pos.z;
		return true;
	}
	return false;
}

EMSCRIPTEN_KEEPALIVE
bool PangeaScript_SetObjectPositionJS(int id, uint32_t generation, float x, float y, float z)
{
	PangeaScriptObjectHandle handle = { id, generation };
	PangeaScriptVector3 pos = { x, y, z };
	return PangeaScript_SetObjectPosition(handle, &pos);
}

EMSCRIPTEN_KEEPALIVE
bool PangeaScript_SetObjectVelocityJS(int id, uint32_t generation, float x, float y, float z)
{
	PangeaScriptObjectHandle handle = { id, generation };
	PangeaScriptVector3 vel = { x, y, z };
	return PangeaScript_SetObjectVelocity(handle, &vel);
}

EMSCRIPTEN_KEEPALIVE
bool PangeaScript_SetObjectRotationJS(int id, uint32_t generation, float x, float y, float z)
{
	PangeaScriptObjectHandle handle = { id, generation };
	PangeaScriptVector3 rotation = { x, y, z };
	return PangeaScript_SetObjectRotation(handle, &rotation);
}

EMSCRIPTEN_KEEPALIVE
bool PangeaScript_SetObjectScaleJS(int id, uint32_t generation, float scale)
{
	PangeaScriptObjectHandle handle = { id, generation };
	return PangeaScript_SetObjectScale(handle, scale);
}

EMSCRIPTEN_KEEPALIVE
bool PangeaScript_SetObjectAnimationJS(int id, uint32_t generation, int animation, float speed, float blendSeconds)
{
	PangeaScriptObjectHandle handle = { id, generation };
	return PangeaScript_SetObjectAnimation(handle, animation, speed, blendSeconds);
}

EMSCRIPTEN_KEEPALIVE
bool PangeaScript_SetObjectAnimationNamedJS(int id, uint32_t generation, const char* animation, float speed, float blendSeconds)
{
	PangeaScriptObjectHandle handle = { id, generation };
	return PangeaScript_SetObjectAnimationNamed(handle, animation, speed, blendSeconds);
}

EMSCRIPTEN_KEEPALIVE
bool PangeaScript_DeleteObjectJS(int id, uint32_t generation)
{
	PangeaScriptObjectHandle handle = { id, generation };
	return PangeaScript_DeleteObject(handle);
}

EMSCRIPTEN_KEEPALIVE
int PangeaScript_SpawnNativeJS(const char* id, float x, float y, float z, int param0, int param1, int param2, int param3, int* outId, uint32_t* outGen)
{
	PangeaScriptObjectHandle handle = {0, 0};
	const int params[4] = {param0, param1, param2, param3};
	PangeaScriptStatus status = PangeaScript_SpawnNative(id, x, y, z, params, &handle);
	if (status == PANGEA_SCRIPT_OK)
	{
		*outId = handle.id;
		*outGen = handle.generation;
	}
	return (int) status;
}

EMSCRIPTEN_KEEPALIVE
int PangeaScript_RegisterScriptedObjectJS(const char* id, float x, float y, float z, int* outId, uint32_t* outGen)
{
	PangeaScriptObjectHandle handle = {0, 0};
	PangeaScriptStatus status = PangeaScript_RegisterScriptedObject(id, x, y, z, &handle);
	if (status == PANGEA_SCRIPT_OK)
	{
		*outId = handle.id;
		*outGen = handle.generation;
	}
	return (int) status;
}

EMSCRIPTEN_KEEPALIVE
int PangeaScript_ProbeScriptedObjectJS(const char* id, float x, float y, float z)
{
	PangeaScriptObjectHandle handle = {0, 0};
	PangeaScriptStatus status = PangeaScript_RegisterScriptedObject(id, x, y, z, &handle);
	if (status != PANGEA_SCRIPT_OK) return (int)status;
	PangeaScriptFrameContext frame = gHasCurrentCallbackFrame ? gCurrentCallbackFrame
		: gHasLastFrameContext ? gLastFrameContext : (PangeaScriptFrameContext){0};
	PangeaScriptObjectFrameResult result;
	status = PangeaScript_CallObjectFrame(handle, &frame, &result);
	if (PangeaScript_ObjectExists(handle) && !PangeaScript_DeleteObject(handle) && status == PANGEA_SCRIPT_OK)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	return (int)status;
}

EMSCRIPTEN_KEEPALIVE
int PangeaScript_ProbeNativeObjectJS(const char* id, float x, float y, float z)
{
	PangeaScriptObjectHandle handle = {0, 0};
	const int params[4] = {0, 0, 0, 0};
	PangeaScriptStatus status = PangeaScript_SpawnNative(id, x, y, z, params, &handle);
	if (status != PANGEA_SCRIPT_OK)
		return (int)status;
	if (handle.id <= 0 || handle.generation == 0 || !PangeaScript_DeleteObject(handle))
		return (int)PANGEA_SCRIPT_RUNTIME_ERROR;
	return (int)status;
}

EMSCRIPTEN_KEEPALIVE
int PangeaScript_ProbeTerrainReplacementJS(int itemIndex, int nativeType, float x, float z)
{
	return PangeaScript_GetTerrainReplacement(itemIndex, nativeType, x, z) != NULL
		? (int)PANGEA_SCRIPT_OK
		: (int)PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
}

EMSCRIPTEN_KEEPALIVE
void* gPangeaScriptPreserveStatus[] = {
	(void*)PangeaScript_GetStatusEnabled,
	(void*)PangeaScript_GetStatusConfigLoaded,
	(void*)PangeaScript_GetStatusBundleLoaded,
	(void*)PangeaScript_GetStatusActiveScriptPath,
	(void*)PangeaScript_GetStatusLastError,
	(void*)PangeaScript_GetStatusErrorCount,
	(void*)PangeaScript_GetStatusBudgetExceededCount,
	(void*)PangeaScript_GetStatusHooksCalledCount,
	(void*)PangeaScript_GetStatusScriptsDisabled,
	(void*)PangeaScript_GetStatusLifecycleTraceJSON,
	(void*)PangeaScript_GetStatusInspectorJSON,
	(void*)PangeaScript_GetObjectInspectorPageJSON,
	(void*)PangeaScript_GetObjectInspectorJSON,
	(void*)PangeaScript_GetObjectStateInspectorJSON,
	(void*)PangeaScript_GetRuntimeFingerprint,
	(void*)PangeaScript_LogJS,
	(void*)PangeaScript_GetObjectPositionJS,
	(void*)PangeaScript_SetObjectPositionJS,
	(void*)PangeaScript_SetObjectVelocityJS,
	(void*)PangeaScript_SetObjectRotationJS,
	(void*)PangeaScript_SetObjectScaleJS,
	(void*)PangeaScript_SetObjectAnimationJS,
	(void*)PangeaScript_SetObjectAnimationNamedJS,
	(void*)PangeaScript_DeleteObjectJS,
	(void*)PangeaScript_SpawnNativeJS,
	(void*)PangeaScript_RegisterScriptedObjectJS,
	(void*)PangeaScript_ProbeScriptedObjectJS,
	(void*)PangeaScript_ProbeNativeObjectJS,
	(void*)PangeaScript_ProbeTerrainReplacementJS
};
#endif
