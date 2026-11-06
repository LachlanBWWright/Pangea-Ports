#include "myglobals.h"
#include "externs.h"
#include "object.h"
#include "objecttypes.h"
#include "shape.h"
#include "triggers.h"
#include "ScriptBindings.h"
#include "ScriptGeometry.h"
#include <assert.h>
#include <stdio.h>

Ptr gSHAPE_HEADER_Ptrs[MAX_SHAPE_GROUPS][MAX_SHAPES_IN_FILE];
ObjNode* gMyNodePtr;
static PangeaScriptFrameContext gScriptFrameContext;
static PangeaScriptCustomObjectDefinition definition;
static ObjNode actor;
static FrameHeader frame = {.width = 13, .height = 21};
static char shape[64];
static int allocations, deletions, customGroup = 7;
static bool failAllocation, failRegistration, triggerDeletes;
static int expectedAnimation;
static PangeaScriptObjectHandle triggerPlayer;

static int GetCustomShapeGroup(const char* path)
{
	assert(strcmp(path, "Data/Shapes/Custom.shapes") == 0);
	return customGroup;
}

const PangeaScriptCustomObjectDefinition* PangeaScript_GetCustomObjectDefinition(const char* id)
{
	return strcmp(id, definition.id) == 0 ? &definition : NULL;
}

ObjNode* MakeNewShape(long group, long type, long animation, short x, short y, short z,
	void (*move)(void), Boolean relative)
{
	assert(group >= 0 && group < MAX_SHAPE_GROUPS && type == 0);
	assert(animation == expectedAnimation && !move && relative == PLAYFIELD_RELATIVE);
	allocations++;
	if (failAllocation) return NULL;
	memset(&actor, 0, sizeof(actor));
	actor.X.Int = x;
	actor.Y.Int = y;
	actor.Z = z;
	actor.SpriteGroupNum = group;
	return &actor;
}

const FrameHeader* GetFrameHeader(long group, long type, long number,
	const uint8_t** pixels, const uint8_t** mask)
{
	(void)group; (void)type; (void)number;
	assert(!pixels && !mask);
	return &frame;
}

void CalcObjectBox2(ObjNode* object)
{
	object->LeftSide = object->X.Int + object->LeftOff;
	object->RightSide = object->X.Int + object->RightOff;
	object->TopSide = object->Y.Int + object->TopOff;
	object->BottomSide = object->Y.Int + object->BottomOff;
}

void MikeScript_RegisterObject(ObjNode* object, const char* id, const char* category)
{
	assert(object == &actor && strcmp(id, definition.id) == 0);
	assert(strcmp(category, "customObject") == 0);
	if (failRegistration) return;
	object->ScriptObjectID = 9;
	object->ScriptObjectGeneration = 2;
}

void DeleteObject(ObjNode* object)
{
	assert(object == &actor);
	deletions++;
}

bool PangeaScript_ObjectExists(PangeaScriptObjectHandle handle)
{
	return (handle.id == 9 && handle.generation == 2) || (handle.id == 1 && handle.generation == 3);
}

bool PangeaScript_CallObjectTriggerWithOther(PangeaScriptObjectHandle handle,
	const PangeaScriptFrameContext* context, unsigned int sides, bool solid, PangeaScriptObjectHandle other)
{
	assert(handle.id == 9 && handle.generation == 2 && context == &gScriptFrameContext);
	assert(sides == ALL_SOLID_SIDES && solid);
	triggerPlayer = other;
	actor.ScriptDeleteRequested = triggerDeletes;
	return true;
}

#include "../src/Scripting/ScriptCustomObjects.inc"

static PangeaScriptStatus Spawn(void)
{
	return SpawnScriptedObject(definition.id, 100, 200, 50, NULL);
}

static void TestValidation(void)
{
	assert(SpawnScriptedObject("missing", 0, 0, 0, NULL) == PANGEA_SCRIPT_INCOMPATIBLE_ITEM);
	const float invalid[] = {NAN, INFINITY, -INFINITY, 32768, -32769};
	for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++)
	{
		assert(SpawnScriptedObject(definition.id, invalid[i], 0, 0, NULL) == PANGEA_SCRIPT_BAD_ARGUMENT);
		assert(SpawnScriptedObject(definition.id, 0, invalid[i], 0, NULL) == PANGEA_SCRIPT_BAD_ARGUMENT);
		assert(SpawnScriptedObject(definition.id, 0, 0, invalid[i], NULL) == PANGEA_SCRIPT_BAD_ARGUMENT);
	}
	definition.visualKind = PANGEA_SCRIPT_VISUAL_CUSTOM_SKELETON;
	assert(Spawn() == PANGEA_SCRIPT_INCOMPATIBLE_ITEM);
	definition.visualKind = PANGEA_SCRIPT_VISUAL_NATIVE_DISPLAY_GROUP;
	definition.modelObject = -1;
	assert(Spawn() == PANGEA_SCRIPT_RUNTIME_ERROR);
	definition.modelObject = MAX_SHAPES_IN_FILE;
	assert(Spawn() == PANGEA_SCRIPT_RUNTIME_ERROR);
	definition.modelObject = 1;
	assert(Spawn() == PANGEA_SCRIPT_RUNTIME_ERROR);
	definition.modelObject = 0;
	definition.initialAnimation = 3;
	assert(Spawn() == PANGEA_SCRIPT_BAD_ARGUMENT);
	definition.initialAnimation = -1;
	assert(Spawn() == PANGEA_SCRIPT_BAD_ARGUMENT);
	definition.initialAnimation = 0;
	assert(allocations == 0);
}

static void TestCollision(void)
{
	const PangeaScriptCollisionPreset presets[] = {PANGEA_SCRIPT_COLLISION_NONE,
		PANGEA_SCRIPT_COLLISION_ENEMY, PANGEA_SCRIPT_COLLISION_PICKUP,
		PANGEA_SCRIPT_COLLISION_TRIGGER_BOX, PANGEA_SCRIPT_COLLISION_PLATFORM,
		PANGEA_SCRIPT_COLLISION_SOLID_BOX};
	const unsigned types[] = {0, CTYPE_ENEMYA, CTYPE_TRIGGER, CTYPE_TRIGGER, CTYPE_MPLATFORM, CTYPE_MISC};
	for (unsigned i = 0; i < sizeof(presets) / sizeof(presets[0]); i++)
	{
		definition.collisionPreset = presets[i];
		assert(Spawn() == PANGEA_SCRIPT_OK && actor.CType == types[i]);
		if (i == 0) continue;
		assert(actor.RightOff - actor.LeftOff == frame.width);
		assert(actor.BottomOff - actor.TopOff == frame.height);
		if (actor.CType == CTYPE_TRIGGER) assert(actor.TriggerType == TRIGTYPE_SCRIPTED);
	}
	definition.collisionBoundsSet = true;
	definition.collisionWidth = 1;
	definition.collisionHeight = 0.25f;
	assert(Spawn() == PANGEA_SCRIPT_OK);
	PangeaScriptBounds bounds;
	assert(MikeScript_GetObjectBounds(&actor, &bounds));
	assert(bounds.min.x == 99 && bounds.max.x == 101 && bounds.min.y == 199 && bounds.max.y == 201);
	const float invalid[] = {0, -1, NAN, INFINITY, 65535};
	for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++)
	{
		definition.collisionWidth = invalid[i];
		assert(Spawn() == PANGEA_SCRIPT_BAD_ARGUMENT);
		definition.collisionWidth = 1;
		definition.collisionHeight = invalid[i];
		assert(Spawn() == PANGEA_SCRIPT_BAD_ARGUMENT);
		definition.collisionHeight = 1;
	}
	definition.collisionBoundsSet = false;
}

static void TestGroupsAndFailures(void)
{
	const char* names[] = {"global", "levelSpecific", "levelSpecific2", "weapons"};
	const int groups[] = {GROUP_MAIN, GROUP_AREA_SPECIFIC, GROUP_AREA_SPECIFIC2, GROUP_WEAPONS};
	for (unsigned i = 0; i < sizeof(groups) / sizeof(groups[0]); i++)
	{
		snprintf(definition.nativeGroup, sizeof(definition.nativeGroup), "%s", names[i]);
		assert(Spawn() == PANGEA_SCRIPT_OK && actor.SpriteGroupNum == groups[i]);
	}
	snprintf(definition.nativeGroup, sizeof(definition.nativeGroup), "unsupported");
	assert(Spawn() == PANGEA_SCRIPT_RUNTIME_ERROR);
	definition.visualKind = PANGEA_SCRIPT_VISUAL_CUSTOM_DISPLAY_GROUP;
	assert(Spawn() == PANGEA_SCRIPT_OK && actor.SpriteGroupNum == 7);
	customGroup = -1;
	assert(Spawn() == PANGEA_SCRIPT_RUNTIME_ERROR);
	customGroup = 7;
	snprintf(definition.initialAnimationName, sizeof(definition.initialAnimationName), "walk");
	snprintf(definition.animationNames[0], sizeof(definition.animationNames[0]), "walk");
	definition.animationIndices[0] = expectedAnimation = 2;
	definition.animationCount = 1;
	PangeaScriptObjectHandle handle = {0};
	assert(SpawnScriptedObject(definition.id, -32768, 32767, 0, &handle) == PANGEA_SCRIPT_OK);
	assert(handle.id == 9 && handle.generation == 2 && actor.X.Int == -32768 && actor.Y.Int == 32767);
	failAllocation = true;
	assert(Spawn() == PANGEA_SCRIPT_RUNTIME_ERROR && deletions == 0);
	failAllocation = false;
	failRegistration = true;
	assert(Spawn() == PANGEA_SCRIPT_RUNTIME_ERROR && deletions == 1);
	failRegistration = false;
}

static void TestTriggers(void)
{
	assert(Spawn() == PANGEA_SCRIPT_OK);
	ObjNode player = {.ScriptObjectID = 1, .ScriptObjectGeneration = 3};
	gMyNodePtr = &player;
	assert(MikeScript_OnCustomTrigger(&actor, ALL_SOLID_SIDES));
	assert(triggerPlayer.id == 1 && triggerPlayer.generation == 3);
	player.ScriptObjectGeneration++;
	assert(MikeScript_OnCustomTrigger(&actor, ALL_SOLID_SIDES));
	assert(triggerPlayer.id == 0);
	triggerDeletes = true;
	assert(!MikeScript_OnCustomTrigger(&actor, ALL_SOLID_SIDES));
	actor.ScriptObjectGeneration++;
	assert(MikeScript_OnCustomTrigger(&actor, ALL_SOLID_SIDES));
	assert(MikeScript_OnCustomTrigger(NULL, ALL_SOLID_SIDES));
}

int main(void)
{
	int32_t offset = 32;
	int16_t count = 3;
	memcpy(shape + SHAPE_HEADER_ANIM_LIST, &offset, sizeof(offset));
	memcpy(shape + offset, &count, sizeof(count));
	for (int i = 0; i < MAX_SHAPE_GROUPS; i++) gSHAPE_HEADER_Ptrs[i][0] = shape;
	snprintf(definition.id, sizeof(definition.id), "test.sprite");
	snprintf(definition.nativeGroup, sizeof(definition.nativeGroup), "global");
	snprintf(definition.modelPath, sizeof(definition.modelPath), "Data/Shapes/Custom.shapes");
	definition.visualKind = PANGEA_SCRIPT_VISUAL_NATIVE_DISPLAY_GROUP;
	TestValidation();
	TestCollision();
	TestGroupsAndFailures();
	TestTriggers();
	return 0;
}
