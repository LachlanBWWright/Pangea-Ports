#include "sandbox.h"
#include "animation.h"
#include "audio.h"
#include "effects.h"
#include "mesh_collision.h"
#include "terrain_visibility.h"
#include "scene_entities.h"
#include "snapshot.h"
#include "input.h"
#include "render_models.h"
#include "camera.h"
#include "geometry.h"
#include "attachments.h"
#include "collision_state.h"
#include "query_shapes.h"
#include "engine_limits.h"
#include "activation.h"
#include "presentation.h"

void Sandbox_AddWorldDataModule(struct lua_State* lua);
#include <lua.h>
#include <lauxlib.h>
#include <math.h>
#include <stdio.h>

int Sandbox_Result(lua_State* lua,bool ok,const char* message)
{
	lua_createtable(lua,0,2);
	lua_pushboolean(lua,ok); lua_setfield(lua,-2,"ok");
	lua_pushstring(lua,message ? message : ""); lua_setfield(lua,-2,"message");
	return 1;
}

bool Sandbox_MutationAllowed(lua_State* lua) { return PangeaScriptBackend_CanMutate(lua); }

bool Sandbox_Number(lua_State* lua,int table,const char* key,float* output)
{
	lua_getfield(lua,table,key);
	bool valid=lua_type(lua,-1)==LUA_TNUMBER && isfinite(lua_tonumber(lua,-1)) && fabs(lua_tonumber(lua,-1))<=10000000;
	if (valid) *output=(float)lua_tonumber(lua,-1);
	lua_pop(lua,1);
	return valid;
}

bool Sandbox_Vector(lua_State* lua,int index,PEVector* output)
{
	index=lua_absindex(lua,index);
	return lua_istable(lua,index) && Sandbox_Number(lua,index,"x",&output->x) && Sandbox_Number(lua,index,"y",&output->y) && Sandbox_Number(lua,index,"z",&output->z);
}

static int camera(lua_State* lua)
{
	PEVector from,to;
	float fov=60;
	bool valid=Sandbox_MutationAllowed(lua) && Sandbox_Vector(lua,1,&from) && Sandbox_Vector(lua,2,&to);
	if (lua_gettop(lua)>=3) valid=valid && lua_type(lua,3)==LUA_TNUMBER && isfinite(lua_tonumber(lua,3)) && (fov=lua_tonumber(lua,3))>=10 && fov<=150;
	if (valid) valid=fabsf(from.x-to.x)+fabsf(from.z-to.z)>.001f;
	if (valid) { gWorld.camera=from; gWorld.target=to; gWorld.fov=fov; }
	return Sandbox_Result(lua,valid,"Camera requires callback context, distinct finite points and FOV 10..150");
}

static int key(lua_State* lua)
{
	const char* name=lua_type(lua,1)==LUA_TSTRING ? lua_tostring(lua,1) : "";
	SDL_Scancode code=SDL_GetScancodeFromName(name);
	lua_pushboolean(lua,code>SDL_SCANCODE_UNKNOWN && code<SDL_SCANCODE_COUNT && gWorld.keys[code]);
	return 1;
}

static int title(lua_State* lua)
{
	size_t length=0;
	const char* text=lua_type(lua,1)==LUA_TSTRING ? lua_tolstring(lua,1,&length) : NULL;
	bool valid=Sandbox_MutationAllowed(lua) && text && length<sizeof(gWorld.title);
	if (valid) snprintf(gWorld.title,sizeof(gWorld.title),"%s",text);
	return Sandbox_Result(lua,valid,"Title requires a callback and fewer than 256 bytes");
}

void Sandbox_InstallModule(lua_State* lua)
{
	Sandbox_InstallPackageLoader(lua);
	static const luaL_Reg functions[]={{"camera",camera},{"key",key},{"title",title},{NULL,NULL}};
	luaL_newlib(lua,functions);
	lua_pushinteger(lua,1); lua_setfield(lua,-2,"version");
	lua_pushstring(lua,gWorld.assetPath); lua_setfield(lua,-2,"assetPath");
	Sandbox_AddTerrainModule(lua);
	Sandbox_AddAssetModule(lua);
	Sandbox_AddSessionModule(lua);
	Sandbox_AddBodyModule(lua);
	Sandbox_AddUIModule(lua);
	Sandbox_AddAnimationModule(lua);
	Sandbox_AddAudioModule(lua);
	Sandbox_AddEffectsModule(lua);
	Sandbox_AddMeshCollisionModule(lua);
	Sandbox_AddTerrainRenderModule(lua);
	Sandbox_AddSceneEntitiesModule(lua);
	Sandbox_AddSnapshotModule(lua);
	Sandbox_AddInputModule(lua);
	Sandbox_AddRenderingModule(lua);
	Sandbox_AddGeometryModule(lua);
	Sandbox_AddCameraModule(lua);
	Sandbox_AddAttachmentModule(lua);
	Sandbox_AddAnimationEventModule(lua);
	Sandbox_AddCollisionModule(lua);
	Sandbox_AddShapeQueryModule(lua);
	Sandbox_AddLimitsModule(lua);
	Sandbox_AddActivationModule(lua);
	Sandbox_AddWorldDataModule(lua);
	Sandbox_AddPresentationModule(lua);
	lua_getglobal(lua,"package"); lua_getfield(lua,-1,"loaded");
	lua_pushvalue(lua,-3); lua_setfield(lua,-2,"engine");
	lua_pop(lua,3);
}
