#include <assert.h>

#include PANGEA_ITEM_HOOK_ADAPTER

#if PANGEA_ITEM_HOOK_GAME == 1
#define PANGEA_ITEM_HOOK_TERRAIN(item) OttoScript_OnTerrainItem(item, 0, 7, 7, 0, 0)
#define PANGEA_ITEM_HOOK_SPLINE OttoScript_OnSplineItem
#elif PANGEA_ITEM_HOOK_GAME == 2
#define PANGEA_ITEM_HOOK_TERRAIN(item) BugdomScript_OnTerrainItem(item, 0, 7, 7, 0, 0)
#define PANGEA_ITEM_HOOK_SPLINE BugdomScript_OnSplineItem
#elif PANGEA_ITEM_HOOK_GAME == 3
#define PANGEA_ITEM_HOOK_TERRAIN(item) Bugdom2Script_OnTerrainItem(item, 0, 7, 7, 0, 0)
#define PANGEA_ITEM_HOOK_SPLINE Bugdom2Script_OnSplineItem
#elif PANGEA_ITEM_HOOK_GAME == 4
#define PANGEA_ITEM_HOOK_TERRAIN(item) NanosaurScript_OnTerrainItem(item, 0, 7, 7, 0, 0)
#elif PANGEA_ITEM_HOOK_GAME == 5
short gVSMode;
#define PANGEA_ITEM_HOOK_TERRAIN(item) Nanosaur2Script_OnTerrainItem(item, 0, 7, 7, 0, 0)
#define PANGEA_ITEM_HOOK_SPLINE Nanosaur2Script_OnSplineItem
#elif PANGEA_ITEM_HOOK_GAME == 6
#define PANGEA_ITEM_HOOK_TERRAIN(item) BillyScript_OnTerrainItem(item, 0, 7, 7, 0, 0)
#define PANGEA_ITEM_HOOK_SPLINE BillyScript_OnSplineItem
#elif PANGEA_ITEM_HOOK_GAME == 7
int gGameMode;
Boolean gNetGameInProgress;
int PangeaNetBridge_IsEnabled(void) { return false; }
#define PANGEA_ITEM_HOOK_TERRAIN(item) CroMagScript_OnTerrainItem(item, 0, 0, 7, 7, 0, 0)
#define PANGEA_ITEM_HOOK_SPLINE CroMagScript_OnSplineItem
#elif PANGEA_ITEM_HOOK_GAME == 8
#define PANGEA_ITEM_HOOK_MAP MikeScript_OnMapItem
#endif

static bool gHandled;
static bool gMarkInUse;

const char* PangeaScript_GetLastError(void) { return ""; }

PangeaScriptStatus PangeaScript_CallTerrainItemHook(PangeaScriptTerrainItemContext* context)
{
	context->handled = gHandled;
	context->markInUse = gMarkInUse;
	return PANGEA_SCRIPT_OK;
}

PangeaScriptStatus PangeaScript_CallSplineItemHook(PangeaScriptSplineItemContext* context)
{
	context->handled = gHandled;
	context->markInUse = gMarkInUse;
	return PANGEA_SCRIPT_OK;
}

PangeaScriptStatus PangeaScript_CallMapItemHook(PangeaScriptMapItemContext* context)
{
	context->handled = gHandled;
	context->markInUse = gMarkInUse;
	return PANGEA_SCRIPT_OK;
}

int main(void)
{
	for (int handled = 0; handled <= 1; handled++)
	for (int markInUse = 0; markInUse <= 1; markInUse++)
	{
		gHandled = handled;
		gMarkInUse = markInUse;
#ifdef PANGEA_ITEM_HOOK_MAP
		ObjectEntryType item = {.type = 7};
		assert(PANGEA_ITEM_HOOK_MAP(&item, 0, 0, 7) == handled);
		assert(((item.type & ITEM_IN_USE) != 0) == (handled && markInUse));
		assert((item.type & ITEM_NUM) == 7);
#else
		TerrainItemEntryType item = {.flags = 2};
		assert(PANGEA_ITEM_HOOK_TERRAIN(&item) == handled);
		assert(((item.flags & ITEM_FLAGS_INUSE) != 0) == (handled && markInUse));
		assert((item.flags & 2) != 0);
#ifdef PANGEA_ITEM_HOOK_SPLINE
		SplineItemType splineItem = {.flags = 2};
		assert(PANGEA_ITEM_HOOK_SPLINE(&splineItem, 0, 0) == handled);
		assert(((splineItem.flags & ITEM_FLAGS_INUSE) != 0) == (handled && markInUse));
		assert((splineItem.flags & 2) != 0);
#endif
#endif
	}
	return 0;
}
