#include "sandbox.h"
#include "mesh_collision.h"
#include "collision_state.h"
#include "engine_limits.h"

PangeaScriptGameInfo Sandbox_GameInfo(void)
{
	static PangeaScriptGameplayOps gameplay={.sampleTerrain=Sandbox_Sample,.overlapBox=Sandbox_Overlap,.visitGeometry=Sandbox_Geometry,
		.usesObjectGeometry=Sandbox_UsesMeshGeometry,.queryObjectGeometry=Sandbox_MeshQuery,
		.geometrySurfaces=(1u<<PANGEA_SCRIPT_SURFACE_TERRAIN)|(1u<<PANGEA_SCRIPT_SURFACE_FENCE)};
	gameplay.collisionCategories=Sandbox_CollisionCategories(); gameplay.collisionCategoryCount=Sandbox_CollisionCategoryCount();
	static const char* hooks[]={"onGameStart","onLevelLoad","onLevelStart","onFrame","onObjectFrame","onLevelUnload","onGameShutdown"};
	return (PangeaScriptGameInfo){.gameId="PangeaSandbox",.gameName="Pangea Sandbox",.spawnScripted=Sandbox_Spawn,.gameplay=&gameplay,
		.installModules=Sandbox_InstallModule,.supportedHooks=hooks,.supportedHookCount=7,.loadPersistent=Sandbox_LoadPersistent,.savePersistent=Sandbox_SavePersistent,
		.getRuntimeLimits=Sandbox_ScriptRuntimeLimits};
}
