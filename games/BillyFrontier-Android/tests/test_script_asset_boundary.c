#include "game.h"
#include <assert.h>
#include <setjmp.h>

extern jmp_buf gPangeaScriptFatalJump;
extern bool gPangeaScriptFatalBoundaryActive;
extern bool PangeaScript_LoadCustomBG3D(FSSpec* spec, int group);
extern bool PangeaScript_LoadCustomSkeleton(Byte type, FSSpec* skeletonSpec, FSSpec* modelSpec);

int gNumObjectsInBG3DGroupList[MAX_BG3D_GROUPS];
static int importCount, abortCount, freeCount, lastGroup, lastType;
static enum { LOAD_SUCCESS, LOAD_EMPTY, LOAD_FATAL } loadMode;

void ImportBG3D(FSSpec* spec, int group)
{
	assert(spec && gPangeaScriptFatalBoundaryActive);
	importCount++;
	if (loadMode == LOAD_FATAL) longjmp(gPangeaScriptFatalJump, 1);
	gNumObjectsInBG3DGroupList[group] = loadMode == LOAD_SUCCESS ? 2 : 0;
}

void AbortBG3DImport(int group)
{
	assert(!gPangeaScriptFatalBoundaryActive);
	abortCount++;
	lastGroup = group;
	gNumObjectsInBG3DGroupList[group] = 0;
}

Boolean LoadCustomSkeleton(Byte type, FSSpec* skeletonSpec, FSSpec* modelSpec)
{
	assert(type < MAX_SKELETON_TYPES && skeletonSpec && modelSpec);
	assert(gPangeaScriptFatalBoundaryActive);
	importCount++;
	if (loadMode == LOAD_FATAL) longjmp(gPangeaScriptFatalJump, 1);
	return loadMode == LOAD_SUCCESS;
}

void FreeSkeletonFile(Byte type)
{
	assert(!gPangeaScriptFatalBoundaryActive);
	freeCount++;
	lastType = type;
}

int main(void)
{
	FSSpec model = {0}, skeleton = {0};
	int group = MODEL_GROUP_SCRIPT_CUSTOM_BASE;
	Byte type = SKELETON_TYPE_SCRIPT_CUSTOM_BASE;
	assert(!PangeaScript_LoadCustomBG3D(NULL, group));
	assert(!PangeaScript_LoadCustomBG3D(&model, -1));
	assert(!PangeaScript_LoadCustomBG3D(&model, MAX_BG3D_GROUPS));
	assert(!PangeaScript_LoadCustomSkeleton(type, NULL, &model));
	assert(!PangeaScript_LoadCustomSkeleton(type, &skeleton, NULL));
	assert(!PangeaScript_LoadCustomSkeleton(MAX_SKELETON_TYPES, &skeleton, &model));
	assert(importCount == 0 && abortCount == 0 && freeCount == 0);
	loadMode = LOAD_FATAL;
	assert(!PangeaScript_LoadCustomBG3D(&model, group));
	assert(abortCount == 1 && lastGroup == group && !gPangeaScriptFatalBoundaryActive);
	loadMode = LOAD_EMPTY;
	assert(!PangeaScript_LoadCustomBG3D(&model, group));
	assert(abortCount == 2 && gNumObjectsInBG3DGroupList[group] == 0);
	loadMode = LOAD_SUCCESS;
	assert(PangeaScript_LoadCustomBG3D(&model, group));
	assert(abortCount == 2 && gNumObjectsInBG3DGroupList[group] == 2);
	assert(!gPangeaScriptFatalBoundaryActive);
	loadMode = LOAD_FATAL;
	assert(!PangeaScript_LoadCustomSkeleton(type, &skeleton, &model));
	assert(abortCount == 3 && freeCount == 1 && lastType == type);
	assert(lastGroup == MODEL_GROUP_SKELETONBASE + type && !gPangeaScriptFatalBoundaryActive);
	loadMode = LOAD_EMPTY;
	assert(!PangeaScript_LoadCustomSkeleton(type, &skeleton, &model));
	assert(!gPangeaScriptFatalBoundaryActive);
	loadMode = LOAD_SUCCESS;
	assert(PangeaScript_LoadCustomSkeleton(type, &skeleton, &model));
	assert(freeCount == 1 && abortCount == 3 && !gPangeaScriptFatalBoundaryActive);
	assert(importCount == 6);
	return 0;
}
