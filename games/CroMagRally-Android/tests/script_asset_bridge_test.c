#include "../Source/Scripting/ScriptBG3DBridge.c"
#include <assert.h>

int gNumObjectsInBG3DGroupList[MAX_BG3D_GROUPS];
static int importedGroup;
static int abortedGroup;
static int freedSkeleton;
static int loadCalls;
static bool failImport;
static bool emptyImport;
static bool failSkeleton;
static bool rejectSkeleton;

void ImportBG3D(FSSpec* spec, int group)
{
	assert(spec && gPangeaScriptFatalBoundaryActive);
	importedGroup = group;
	loadCalls++;
	gNumObjectsInBG3DGroupList[group] = emptyImport ? 0 : 3;
	if (failImport) longjmp(gPangeaScriptFatalJump, 1);
}

void AbortBG3DImport(int group)
{
	assert(!gPangeaScriptFatalBoundaryActive);
	abortedGroup = group;
	gNumObjectsInBG3DGroupList[group] = 0;
}

Boolean LoadCustomSkeleton(Byte type, FSSpec* skeleton, FSSpec* model)
{
	assert(skeleton && model && gPangeaScriptFatalBoundaryActive);
	assert(type < MAX_SKELETON_TYPES);
	loadCalls++;
	if (failSkeleton) longjmp(gPangeaScriptFatalJump, 1);
	return !rejectSkeleton;
}

void FreeSkeletonFile(Byte type)
{
	assert(!gPangeaScriptFatalBoundaryActive);
	freedSkeleton = type;
}

int main(void)
{
	FSSpec spec = {0};
	abortedGroup = freedSkeleton = -1;
	assert(!PangeaScript_LoadCustomBG3D(NULL, 0));
	assert(!PangeaScript_LoadCustomBG3D(&spec, -1));
	assert(!PangeaScript_LoadCustomBG3D(&spec, MAX_BG3D_GROUPS));
	assert(!PangeaScript_LoadCustomSkeleton(0, NULL, &spec));
	assert(!PangeaScript_LoadCustomSkeleton(0, &spec, NULL));
	assert(!PangeaScript_LoadCustomSkeleton(MAX_SKELETON_TYPES, &spec, &spec));
	assert(loadCalls == 0 && !gPangeaScriptFatalBoundaryActive);

	int group = MODEL_GROUP_SCRIPT_CUSTOM_BASE;
	failImport = true;
	assert(!PangeaScript_LoadCustomBG3D(&spec, group));
	assert(importedGroup == group && abortedGroup == group);
	assert(gNumObjectsInBG3DGroupList[group] == 0 && !gPangeaScriptFatalBoundaryActive);
	failImport = false;
	emptyImport = true;
	abortedGroup = -1;
	assert(!PangeaScript_LoadCustomBG3D(&spec, group));
	assert(abortedGroup == group);
	emptyImport = false;
	abortedGroup = -1;
	assert(PangeaScript_LoadCustomBG3D(&spec, group));
	assert(gNumObjectsInBG3DGroupList[group] == 3 && abortedGroup == -1);
	assert(!gPangeaScriptFatalBoundaryActive);

	Byte type = SKELETON_TYPE_SCRIPT_CUSTOM_BASE;
	failSkeleton = true;
	assert(!PangeaScript_LoadCustomSkeleton(type, &spec, &spec));
	assert(abortedGroup == MODEL_GROUP_SKELETONBASE + type && freedSkeleton == type);
	assert(!gPangeaScriptFatalBoundaryActive);
	failSkeleton = false;
	rejectSkeleton = true;
	assert(!PangeaScript_LoadCustomSkeleton(type, &spec, &spec));
	assert(!gPangeaScriptFatalBoundaryActive);
	rejectSkeleton = false;
	assert(PangeaScript_LoadCustomSkeleton(type, &spec, &spec));
	assert(!gPangeaScriptFatalBoundaryActive && loadCalls == 6);
	return 0;
}
