#include "game.h"
#include <assert.h>
#include <setjmp.h>

extern jmp_buf gNanosaur2ScriptFatalJump;
extern bool gNanosaur2ScriptFatalBoundaryActive;
extern bool Nanosaur2Script_LoadCustomBG3D(FSSpec* spec, int group);
extern bool Nanosaur2Script_LoadCustomSkeleton(Byte type, FSSpec* skeletonSpec, FSSpec* modelSpec);

int gNumObjectsInBG3DGroupList[MAX_BG3D_GROUPS];
static int imports, skeletonLoads, abortedGroup = -1, freedSkeleton = -1;
static int importedObjects = 1;
static bool failImport, failSkeleton;
static Boolean skeletonResult = true;

void ImportBG3D(FSSpec* spec, int group, short textureFlags)
{
	assert(spec && textureFlags == -1 && gNanosaur2ScriptFatalBoundaryActive);
	imports++;
	gNumObjectsInBG3DGroupList[group] = importedObjects;
	if (failImport) longjmp(gNanosaur2ScriptFatalJump, 1);
}

void AbortBG3DImport(int group)
{
	assert(!gNanosaur2ScriptFatalBoundaryActive);
	abortedGroup = group;
	gNumObjectsInBG3DGroupList[group] = 0;
}

Boolean LoadCustomSkeleton(Byte type, FSSpec* skeletonSpec, FSSpec* modelSpec)
{
	assert(type >= SKELETON_TYPE_SCRIPT_CUSTOM_BASE && skeletonSpec && modelSpec);
	assert(gNanosaur2ScriptFatalBoundaryActive);
	skeletonLoads++;
	if (failSkeleton) longjmp(gNanosaur2ScriptFatalJump, 1);
	return skeletonResult;
}

void FreeSkeletonFile(Byte type)
{
	assert(!gNanosaur2ScriptFatalBoundaryActive);
	freedSkeleton = type;
}

static void TestModels(FSSpec* spec)
{
	int group = MODEL_GROUP_SCRIPT_CUSTOM_BASE;
	assert(!Nanosaur2Script_LoadCustomBG3D(NULL, group));
	assert(!Nanosaur2Script_LoadCustomBG3D(spec, -1));
	assert(!Nanosaur2Script_LoadCustomBG3D(spec, MAX_BG3D_GROUPS));
	assert(imports == 0 && abortedGroup == -1);
	assert(Nanosaur2Script_LoadCustomBG3D(spec, group));
	assert(imports == 1 && !gNanosaur2ScriptFatalBoundaryActive);
	importedObjects = 0;
	assert(!Nanosaur2Script_LoadCustomBG3D(spec, group));
	assert(abortedGroup == group && !gNanosaur2ScriptFatalBoundaryActive);
	importedObjects = 2;
	failImport = true;
	assert(!Nanosaur2Script_LoadCustomBG3D(spec, group));
	assert(gNumObjectsInBG3DGroupList[group] == 0 && !gNanosaur2ScriptFatalBoundaryActive);
	failImport = false;
	assert(Nanosaur2Script_LoadCustomBG3D(spec, group));
	assert(gNumObjectsInBG3DGroupList[group] == 2);
}

static void TestSkeletons(FSSpec* spec)
{
	Byte type = SKELETON_TYPE_SCRIPT_CUSTOM_BASE;
	assert(!Nanosaur2Script_LoadCustomSkeleton(type, NULL, spec));
	assert(!Nanosaur2Script_LoadCustomSkeleton(type, spec, NULL));
	assert(!Nanosaur2Script_LoadCustomSkeleton(MAX_SKELETON_TYPES, spec, spec));
	for (Byte stock = 0; stock < SKELETON_TYPE_SCRIPT_CUSTOM_BASE; stock++)
		assert(!Nanosaur2Script_LoadCustomSkeleton(stock, spec, spec));
	assert(skeletonLoads == 0 && freedSkeleton == -1);
	assert(Nanosaur2Script_LoadCustomSkeleton(type, spec, spec));
	assert(!gNanosaur2ScriptFatalBoundaryActive);
	failSkeleton = true;
	assert(!Nanosaur2Script_LoadCustomSkeleton(type, spec, spec));
	assert(abortedGroup == MODEL_GROUP_SKELETONBASE + type && freedSkeleton == type);
	assert(!gNanosaur2ScriptFatalBoundaryActive);
	failSkeleton = false;
	skeletonResult = false;
	assert(!Nanosaur2Script_LoadCustomSkeleton(type, spec, spec));
	assert(!gNanosaur2ScriptFatalBoundaryActive);
	skeletonResult = true;
	assert(Nanosaur2Script_LoadCustomSkeleton(type, spec, spec));
}

int main(void)
{
	FSSpec spec = {0};
	TestModels(&spec);
	TestSkeletons(&spec);
	return 0;
}
