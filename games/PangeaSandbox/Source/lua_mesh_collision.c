#include "mesh_collision.h"
#include <lua.h>

static int mesh_collider(lua_State* lua)
{
	SandboxActor* actor=Sandbox_LuaActor(lua,1);
	if (!actor || !Sandbox_MutationAllowed(lua) || !lua_istable(lua,2))
		return Sandbox_Result(lua,false,"Mesh collider requires a live model actor, options and callback context");
	lua_getfield(lua,2,"enabled");
	bool valid=lua_isboolean(lua,-1),enabled=lua_toboolean(lua,-1);
	lua_pop(lua,1);
	bool ok=valid && Sandbox_MeshColliderConfigure(actor,enabled);
	return Sandbox_Result(lua,ok,ok ? "" : "Mesh collider requires enabled boolean and a model group within the scene's 131072 triangle budget");
}

void Sandbox_AddMeshCollisionModule(lua_State* lua)
{
	lua_pushcfunction(lua,mesh_collider); lua_setfield(lua,-2,"meshCollider");
}
