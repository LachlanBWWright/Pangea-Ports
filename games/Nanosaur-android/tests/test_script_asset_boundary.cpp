#include "../src/Scripting/Script3DMFBridge.cpp"
#include <cassert>

short gNumObjectsInGroupList[MAX_3DMF_GROUPS];
TQ3MetaFile* gObjectGroupFile[MAX_3DMF_GROUPS];
GLuint* gObjectGroupTextures[MAX_3DMF_GROUPS];
static int loadCalls, cleanupCalls, skeletonCleanupCalls;
static bool fatalLoad, emptyLoad;

void LoadGrouped3DMF(FSSpec*, Byte group)
{
	loadCalls++;
	assert(gPangeaScriptFatalBoundaryActive);
	gNumObjectsInGroupList[group] = 1;
	if (fatalLoad) longjmp(gPangeaScriptFatalJump, 1);
	if (emptyLoad) gNumObjectsInGroupList[group] = 0;
}

void Free3DMFGroup(Byte group)
{
	assert(!gPangeaScriptFatalBoundaryActive);
	cleanupCalls++;
	gNumObjectsInGroupList[group] = 0;
	gObjectGroupFile[group] = nullptr;
	gObjectGroupTextures[group] = nullptr;
}

Boolean LoadCustomSkeleton(Byte, FSSpec*, FSSpec*)
{
	assert(gPangeaScriptFatalBoundaryActive);
	if (fatalLoad) longjmp(gPangeaScriptFatalJump, 1);
	return true;
}

void FreeSkeletonFile(Byte)
{
	assert(!gPangeaScriptFatalBoundaryActive);
	skeletonCleanupCalls++;
}

int main()
{
	FSSpec spec = {};
	Byte group = MODEL_GROUP_SCRIPT_CUSTOM_BASE;
	assert(!NanosaurScript_LoadCustom3DMF(nullptr, group));
	assert(!NanosaurScript_LoadCustom3DMF(&spec, MAX_3DMF_GROUPS));
	assert(loadCalls == 0 && cleanupCalls == 0);
	fatalLoad = true;
	assert(!NanosaurScript_LoadCustom3DMF(&spec, group));
	assert(cleanupCalls == 1 && gNumObjectsInGroupList[group] == 0 && !gPangeaScriptFatalBoundaryActive);
	fatalLoad = false;
	assert(NanosaurScript_LoadCustom3DMF(&spec, group));
	assert(gNumObjectsInGroupList[group] == 1 && !gPangeaScriptFatalBoundaryActive);
	emptyLoad = true;
	assert(!NanosaurScript_LoadCustom3DMF(&spec, group));
	assert(cleanupCalls == 2 && !gPangeaScriptFatalBoundaryActive);
	Byte type = SKELETON_TYPE_SCRIPT_CUSTOM_BASE;
	assert(!NanosaurScript_LoadCustomSkeleton(type, nullptr, &spec));
	assert(!NanosaurScript_LoadCustomSkeleton(MAX_SKELETON_TYPES, &spec, &spec));
	fatalLoad = true;
	assert(!NanosaurScript_LoadCustomSkeleton(type, &spec, &spec));
	assert(skeletonCleanupCalls == 1 && !gPangeaScriptFatalBoundaryActive);
	fatalLoad = false;
	assert(NanosaurScript_LoadCustomSkeleton(type, &spec, &spec));
	assert(!gPangeaScriptFatalBoundaryActive);
	return 0;
}
