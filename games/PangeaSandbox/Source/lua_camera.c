#include "sandbox.h"
#include "camera.h"
#include <lua.h>
#include <lauxlib.h>
#include <math.h>

static bool optional_number(lua_State* l,int table,const char* key,float* value)
{
 lua_getfield(l,table,key); bool absent=lua_isnil(l,-1); lua_pop(l,1);
 return absent || Sandbox_Number(l,table,key,value);
}
static bool optional_vector(lua_State* l,int table,const char* key,PEVector* value)
{
 lua_getfield(l,table,key); bool valid=lua_isnil(l,-1)||Sandbox_Vector(l,-1,value); lua_pop(l,1); return valid;
}
static bool optional_bool(lua_State* l,int table,const char* key,bool* value)
{
 lua_getfield(l,table,key); bool valid=lua_isnil(l,-1)||lua_isboolean(l,-1);
 if (lua_isboolean(l,-1)) *value=lua_toboolean(l,-1);
 lua_pop(l,1);return valid;
}
static bool color(lua_State* l,const char* key,PEColor* value)
{
 lua_getfield(l,1,key); if (lua_isnil(l,-1)) { lua_pop(l,1);return true; }
 int at=lua_gettop(l); bool valid=lua_istable(l,at)&&Sandbox_Number(l,at,"r",&value->r)&&Sandbox_Number(l,at,"g",&value->g)&&Sandbox_Number(l,at,"b",&value->b)&&optional_number(l,at,"a",&value->a);
 lua_pop(l,1);return valid&&value->r>=0&&value->r<=1&&value->g>=0&&value->g<=1&&value->b>=0&&value->b<=1&&value->a>=0&&value->a<=1;
}
static void publish(int id,SandboxView v)
{
 gSandboxViews[id]=v;
 if (!id) { gWorld.camera=v.camera;gWorld.target=v.target;gWorld.fov=v.fov; }
}
static int view_id(lua_State* l)
{
 if (!lua_isinteger(l,1)) return -1;
 lua_Integer id=lua_tointeger(l,1);
 return id>=1&&id<=SANDBOX_VIEWS?(int)id-1:-1;
}
static int camera(lua_State* l)
{
 SandboxView v=gSandboxViews[0];
 bool valid=Sandbox_MutationAllowed(l)&&Sandbox_Vector(l,1,&v.camera)&&Sandbox_Vector(l,2,&v.target);
 if (lua_gettop(l)>=3) { valid=valid&&lua_type(l,3)==LUA_TNUMBER; if (valid) v.fov=lua_tonumber(l,3); }
 /* A vertical look direction needs a different fallback up axis. Explicit view(up) remains authoritative. */
 PEVector r,u,f;
 if (valid&&!Sandbox_CameraBasis(&v,&r,&u,&f)) v.up=(PEVector){0,0,1};
 valid=valid&&Sandbox_ViewValid(&v); if (valid) publish(0,v);
 return Sandbox_Result(l,valid,"camera requires finite distinct points and a valid FOV");
}
static int view(lua_State* l)
{
 int id=view_id(l);
 bool valid=Sandbox_MutationAllowed(l)&&id>=0&&id<SANDBOX_VIEWS&&lua_istable(l,2);
 SandboxView v=valid?gSandboxViews[id]:gSandboxViews[0];
 valid=valid&&optional_vector(l,2,"position",&v.camera)&&optional_vector(l,2,"target",&v.target)&&optional_vector(l,2,"up",&v.up)&&
  optional_number(l,2,"fov",&v.fov)&&optional_number(l,2,"near",&v.nearClip)&&optional_number(l,2,"far",&v.farClip)&&
  optional_number(l,2,"orthoHeight",&v.orthoHeight)&&optional_number(l,2,"x",&v.x)&&optional_number(l,2,"y",&v.y)&&optional_number(l,2,"width",&v.width)&&optional_number(l,2,"height",&v.height)&&
  optional_bool(l,2,"orthographic",&v.orthographic)&&optional_bool(l,2,"enabled",&v.enabled)&&Sandbox_ViewValid(&v);
 if (valid) publish(id,v);
 return Sandbox_Result(l,valid,"view requires index 1..4, a nonparallel up vector, positive clips and a normalized viewport");
}
static int environment(lua_State* l)
{
 SandboxEnvironment e=gSandboxEnvironment;
 bool valid=Sandbox_MutationAllowed(l)&&lua_istable(l,1)&&color(l,"clear",&e.clear)&&color(l,"ambient",&e.ambient)&&color(l,"diffuse",&e.diffuse)&&color(l,"fog",&e.fog)&&
  optional_vector(l,1,"lightDirection",&e.light)&&optional_number(l,1,"fogStart",&e.fogStart)&&optional_number(l,1,"fogEnd",&e.fogEnd)&&optional_bool(l,1,"lighting",&e.lighting)&&optional_bool(l,1,"fogEnabled",&e.fogEnabled)&&e.fogStart>=0&&e.fogEnd>e.fogStart;
 valid=valid&&Sandbox_EnvironmentValid(&e);
 if (valid) gSandboxEnvironment=e;
 return Sandbox_Result(l,valid,"environment requires bounded colors and fogEnd > fogStart >= 0");
}
static void vector(lua_State* l,PEVector v)
{
 lua_createtable(l,0,3); lua_pushnumber(l,v.x);lua_setfield(l,-2,"x");lua_pushnumber(l,v.y);lua_setfield(l,-2,"y");lua_pushnumber(l,v.z);lua_setfield(l,-2,"z");
}
static bool dimensions(int id,int* width,int* height,float* aspect)
{
 if (id<0||id>=SANDBOX_VIEWS||!gWorld.window) return false;
 SDL_GetWindowSizeInPixels(gWorld.window,width,height);
 const SandboxView* v=&gSandboxViews[id]; if (*width<1||*height<1||!v->enabled) return false;
 *aspect=(*width*v->width)/(*height*v->height);return true;
}
static int project(lua_State* l)
{
 int id=view_id(l),width,height;float aspect;PEVector p,out;
 if (!dimensions(id,&width,&height,&aspect)||!Sandbox_Vector(l,2,&p)||!Sandbox_CameraProject(&gSandboxViews[id],aspect,p,&out)) { lua_pushnil(l);return 1; }
 SandboxView* v=&gSandboxViews[id]; out.x=(v->x+out.x*v->width)*width;out.y=(v->y+out.y*v->height)*height;vector(l,out);return 1;
}
static int ray(lua_State* l)
{
 int id=view_id(l),width,height;float aspect;PEVector origin,direction;
 if (!dimensions(id,&width,&height,&aspect)||lua_type(l,2)!=LUA_TNUMBER||lua_type(l,3)!=LUA_TNUMBER) { lua_pushnil(l);return 1; }
 SandboxView* v=&gSandboxViews[id];float x=(lua_tonumber(l,2)/width-v->x)/v->width,y=(lua_tonumber(l,3)/height-v->y)/v->height;
 if (!Sandbox_CameraRay(v,aspect,x,y,&origin,&direction)) { lua_pushnil(l);return 1; }
 vector(l,origin);vector(l,direction);return 2;
}
void Sandbox_AddCameraModule(lua_State* l)
{
 static const luaL_Reg functions[]={{"camera",camera},{"view",view},{"environment",environment},{"worldToScreen",project},{"screenRay",ray},{NULL,NULL}};luaL_setfuncs(l,functions,0);
}
