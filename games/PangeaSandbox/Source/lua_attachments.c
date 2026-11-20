#include "attachments.h"
#include <lua.h>
#include <lauxlib.h>

static bool options(lua_State* lua,int index,PEVector* p,PEVector* r,PEVector* s)
{
 *p=(PEVector){0}; *r=(PEVector){0}; *s=(PEVector){1,1,1};
 if (lua_isnoneornil(lua,index)) return true;
 if (!lua_istable(lua,index)) return false;
 const char* names[]={"position","rotation","scale"}; PEVector* values[]={p,r,s};
 for (int i=0;i<3;i++)
 {
  lua_getfield(lua,index,names[i]);
  bool ok=lua_isnil(lua,-1) || Sandbox_Vector(lua,-1,values[i]);
  lua_pop(lua,1); if (!ok) return false;
 }
 return true;
}
static int transform(lua_State* lua)
{
 SandboxActor* actor=Sandbox_LuaActor(lua,1); PEVector p,r,s;
 bool ok=actor && Sandbox_MutationAllowed(lua) && options(lua,2,&p,&r,&s) && Sandbox_SetTransform(actor,p,r,s);
 return Sandbox_Result(lua,ok,ok ? "" : "Transform requires a live actor and finite local position/rotation/nonzero scale vectors");
}
static int attach(lua_State* lua)
{
 SandboxActor* child=Sandbox_LuaActor(lua,1); SandboxActor* parent=Sandbox_LuaActor(lua,2);
 PEVector p,r,s; int joint=-1;
 bool ok=child && parent && Sandbox_MutationAllowed(lua) && options(lua,3,&p,&r,&s);
 if (ok && lua_istable(lua,3))
 {
  lua_getfield(lua,3,"joint");
  if (!lua_isnil(lua,-1))
  {
   ok=lua_isinteger(lua,-1) && lua_tointeger(lua,-1)>=0 && lua_tointeger(lua,-1)<=65535;
   if (ok) joint=(int)lua_tointeger(lua,-1);
  }
  lua_pop(lua,1);
 }
 ok=ok && Sandbox_Attach(child,parent,joint,p,r,s);
 return Sandbox_Result(lua,ok,ok ? "" : "Attach requires live actors, an acyclic hierarchy and a valid optional joint/local transform");
}
static int detach(lua_State* lua)
{
 SandboxActor* actor=Sandbox_LuaActor(lua,1);
 bool ok=actor && Sandbox_MutationAllowed(lua) && Sandbox_Detach(actor);
 return Sandbox_Result(lua,ok,ok ? "" : "Detach requires a live actor and callback context");
}
static int matrix(lua_State* lua)
{
 SandboxActor* actor=Sandbox_LuaActor(lua,1); float value[16];
 if (!Sandbox_ActorWorldMatrix(actor,value)) { lua_pushnil(lua); return 1; }
 lua_createtable(lua,16,0);
 for (int i=0;i<16;i++) { lua_pushnumber(lua,value[i]); lua_rawseti(lua,-2,i+1); }
 return 1;
}
void Sandbox_AddAttachmentModule(lua_State* lua)
{
 lua_pushcfunction(lua,transform); lua_setfield(lua,-2,"transform");
 lua_pushcfunction(lua,attach); lua_setfield(lua,-2,"attach");
 lua_pushcfunction(lua,detach); lua_setfield(lua,-2,"detach");
 lua_pushcfunction(lua,matrix); lua_setfield(lua,-2,"worldMatrix");
}
