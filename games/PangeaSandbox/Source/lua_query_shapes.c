#include "query_shapes.h"
#include "collision_state.h"
#include <lua.h>
#include <math.h>

static void push_vector(lua_State* lua,PangeaScriptVector3 value)
{
 lua_createtable(lua,0,3);
 lua_pushnumber(lua,value.x); lua_setfield(lua,-2,"x");
 lua_pushnumber(lua,value.y); lua_setfield(lua,-2,"y");
 lua_pushnumber(lua,value.z); lua_setfield(lua,-2,"z");
}

static bool read_vector(lua_State* lua,int index,PangeaScriptVector3* value)
{
 PEVector parsed;
 if(!Sandbox_Vector(lua,index,&parsed)) return false;
 *value=(PangeaScriptVector3){parsed.x,parsed.y,parsed.z}; return true;
}

static bool options(lua_State* lua,int index,unsigned* mask,PangeaScriptObjectHandle* ignore)
{
 *mask=65535; *ignore=(PangeaScriptObjectHandle){0};
 if(lua_isnoneornil(lua,index)) return true;
 if(!lua_istable(lua,index)) return false;
 lua_getfield(lua,index,"mask"); bool valid=true;
 if(!lua_isnil(lua,-1)) valid=lua_type(lua,-1)==LUA_TSTRING&&Sandbox_CollisionLayer(lua_tostring(lua,-1),mask);
 lua_pop(lua,1); if(!valid) return false;
 lua_getfield(lua,index,"ignore");
 if(!lua_isnil(lua,-1)) { SandboxActor* actor=Sandbox_LuaActor(lua,-1); valid=actor!=NULL; if(actor) *ignore=actor->handle; }
 lua_pop(lua,1); return valid;
}

static int failure(lua_State* lua,const char* message)
{
 lua_pushnil(lua); lua_pushstring(lua,message); return 2;
}

static int run(lua_State* lua,bool capsule,bool sweep)
{
 PangeaScriptVector3 a,b,delta={0}; int radiusIndex=capsule?3:2,deltaIndex=radiusIndex+1;
 if(!read_vector(lua,1,&a)||(capsule&&!read_vector(lua,2,&b))) return failure(lua,"Expected finite center or capsule endpoints");
 if(!capsule) b=a;
 if(lua_type(lua,radiusIndex)!=LUA_TNUMBER) return failure(lua,"Radius must be positive and finite");
 double radius=lua_tonumber(lua,radiusIndex);
 if(!isfinite(radius)||radius<=0||radius>1e15) return failure(lua,"Radius must be positive and finite");
 if(sweep&&!read_vector(lua,deltaIndex,&delta)) return failure(lua,"Expected a finite displacement vector");
 unsigned mask; PangeaScriptObjectHandle ignore;
 if(!options(lua,sweep?deltaIndex+1:deltaIndex,&mask,&ignore)) return failure(lua,"Expected a named collision mask and live ignore handle");
 PangeaScriptCollisionHit hit;
 PangeaScriptStatus status=Sandbox_QueryCapsule(a,b,radius,delta,mask,ignore,&hit);
 if(status!=PANGEA_SCRIPT_OK) return failure(lua,status==PANGEA_SCRIPT_BUDGET_EXCEEDED?"Shape query exceeded its geometry budget":"Shape query failed validation or encountered stale geometry");
 if(!hit.surface) { lua_pushnil(lua); return 1; }
 lua_createtable(lua,0,5);
 lua_pushnumber(lua,hit.fraction); lua_setfield(lua,-2,"fraction");
 push_vector(lua,hit.position); lua_setfield(lua,-2,"position");
 push_vector(lua,hit.normal); lua_setfield(lua,-2,"normal");
 lua_pushstring(lua,hit.surface==PANGEA_SCRIPT_SURFACE_OBJECT?"object":hit.surface==PANGEA_SCRIPT_SURFACE_FENCE?"fence":"terrain"); lua_setfield(lua,-2,"surface");
 if(hit.object.id)
 {
  lua_createtable(lua,0,2);
  lua_pushinteger(lua,hit.object.id); lua_setfield(lua,-2,"id");
  lua_pushinteger(lua,hit.object.generation); lua_setfield(lua,-2,"generation"); lua_setfield(lua,-2,"object");
 }
 return 1;
}
static int sweep_sphere(lua_State* lua) { return run(lua,false,true); }
static int overlap_sphere(lua_State* lua) { return run(lua,false,false); }
static int sweep_capsule(lua_State* lua) { return run(lua,true,true); }
static int overlap_capsule(lua_State* lua) { return run(lua,true,false); }
void Sandbox_AddShapeQueryModule(lua_State* lua)
{
 lua_pushcfunction(lua,sweep_sphere); lua_setfield(lua,-2,"sweepSphere");
 lua_pushcfunction(lua,overlap_sphere); lua_setfield(lua,-2,"overlapSphere");
 lua_pushcfunction(lua,sweep_capsule); lua_setfield(lua,-2,"sweepCapsule");
 lua_pushcfunction(lua,overlap_capsule); lua_setfield(lua,-2,"overlapCapsule");
}
