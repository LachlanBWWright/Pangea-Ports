#include "animation.h"
#include <lua.h>

static const char* event_names[]={"stop","loop","zigzag","gotoMarker","setMarker","sound","setFlag","clearFlag","pause"};

static int events(lua_State* lua)
{
	SandboxActor* actor=Sandbox_LuaActor(lua,1); PEAnimationEvent values[PE_ANIMATION_EVENT_QUEUE]; uint32_t dropped=0;
	if (!actor || !Sandbox_MutationAllowed(lua)) return Sandbox_Result(lua,false,"Animation events require a live actor and callback");
	int count=Sandbox_AnimationEvents(actor,values,PE_ANIMATION_EVENT_QUEUE,&dropped);
	if (count<0) return Sandbox_Result(lua,false,"Actor has no animation");
	lua_createtable(lua,count,1);
	for (int i=0;i<count;i++)
	{
		lua_createtable(lua,0,4);
		lua_pushstring(lua,event_names[values[i].type]); lua_setfield(lua,-2,"kind");
		lua_pushinteger(lua,values[i].type); lua_setfield(lua,-2,"type");
		lua_pushinteger(lua,values[i].value); lua_setfield(lua,-2,"value");
		lua_pushnumber(lua,values[i].time); lua_setfield(lua,-2,"time"); lua_rawseti(lua,-2,i+1);
	}
	lua_pushinteger(lua,dropped); lua_setfield(lua,-2,"dropped"); return 1;
}

static int joint_matrix(lua_State* lua)
{
	SandboxActor* actor=Sandbox_LuaActor(lua,1);
	lua_Integer joint=lua_isinteger(lua,2) ? lua_tointeger(lua,2) : 0; float matrix[16];
	bool ok=actor && joint>=1 && joint<=PE_ANIMATION_BONES;
	if (ok && !lua_isnoneornil(lua,3))
	{
		const PEAnimation* animation=NULL; const PEAnimationPlayer* player=Sandbox_AnimationInfo(actor,&animation);
		int numeric=0; lua_Number time=lua_tonumberx(lua,3,&numeric);
		ok=player && lua_type(lua,3)==LUA_TNUMBER && numeric && PEAnimation_JointMatrixAt(animation,player->clip,(float)time,(int)joint-1,matrix);
	}
	else if (ok) ok=Sandbox_AnimationJointMatrix(actor,(int)joint-1,matrix);
	if (!ok)
		return Sandbox_Result(lua,false,"Joint matrix requires an animated actor and a valid 1-based joint");
	lua_createtable(lua,16,0);
	for (int i=0;i<16;i++) { lua_pushnumber(lua,matrix[i]); lua_rawseti(lua,-2,i+1); }
	return 1;
}

void Sandbox_AddAnimationEventModule(lua_State* lua)
{
	lua_pushcfunction(lua,events); lua_setfield(lua,-2,"animationEvents");
	lua_pushcfunction(lua,joint_matrix); lua_setfield(lua,-2,"jointMatrix");
}
