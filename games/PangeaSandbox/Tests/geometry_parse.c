#include "geometry.h"
#include <lua.h>
#include <lauxlib.h>
#include <assert.h>
#include <stdio.h>

int main(void)
{
	lua_State* lua=luaL_newstate(); assert(lua);
	const char* source="return {vertices={{x=1,u=.25,v=.5},{y=2},{z=3,uv2={x=.75,y=1}}},indices={1,2,3},materials={{r=.5,blend='add',depthWrite=false},{blend='multiply',scaleU=2}}}";
	assert(luaL_dostring(lua,source)==LUA_OK);
	PEModel model={0}; char error[256]={0};
	assert(Sandbox_ReadMesh(lua,1,&model,error,sizeof(error)));
	assert(model.meshes[0].vertexCount==3 && model.meshes[0].layerCount==2);
	assert(model.meshes[0].vertices[0].extraUV[0][0]==.25f);
	assert(model.meshes[0].vertices[2].extraUV[0][0]==.75f);
	assert(model.materials[0].blend==PE_BLEND_ADD && model.materials[0].renderFlags&PE_RENDER_NO_DEPTH_WRITE);
	assert(model.materials[1].scaleU==2 && model.materials[1].scaleV==1);
	PEVertex* retained=model.meshes[0].vertices;
	const char* invalid[]={
		"return {}",
		"return {vertices={{},{},{}},indices={1,2,4}}",
		"return {vertices={{x=0/0},{},{}},indices={1,2,3}}",
		"return {vertices={{uv2='bad'},{},{}},indices={1,2,3}}",
		"return {vertices={{},{},{}},indices={1,2,3.5}}",
		"return {vertices={{},{},{}},indices={1,2,3},materials={{blend='bad'}}}",
		"return {vertices={{},{},{}},indices={1,2,3},materials={{depthWrite='bad'}}}",
	};
	for (size_t i=0;i<sizeof(invalid)/sizeof(invalid[0]);i++)
	{
		lua_settop(lua,0); assert(luaL_dostring(lua,invalid[i])==LUA_OK);
		assert(!Sandbox_ReadMesh(lua,1,&model,error,sizeof(error)) && model.meshes[0].vertices==retained);
		assert(lua_gettop(lua)==1);
	}
	PEModel_Dispose(&model); lua_close(lua);
	puts("Mesh Lua parsing, UV defaults, material states and transactional failure passed");
	return 0;
}
