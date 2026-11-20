#include "animation.h"
#include <lua.h>
#include <lauxlib.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static bool integer_field(lua_State* lua,int table,const char* key,int min,int max,int* output)
{
	lua_getfield(lua,table,key);
	bool ok=lua_isinteger(lua,-1) && lua_tointeger(lua,-1)>=min && lua_tointeger(lua,-1)<=max;
	if (ok) *output=(int)lua_tointeger(lua,-1);
	lua_pop(lua,1); return ok;
}

static bool optional_vector(lua_State* lua,int table,const char* key,PEVector* output)
{
	lua_getfield(lua,table,key); bool ok=lua_isnil(lua,-1) || Sandbox_Vector(lua,-1,output); lua_pop(lua,1); return ok;
}

static bool pose(lua_State* lua,int table,PEJointPose* value)
{
	*value=(PEJointPose){.scale={1,1,1}};
	return lua_istable(lua,table) && optional_vector(lua,table,"translation",&value->translation) &&
		optional_vector(lua,table,"rotation",&value->rotation) && optional_vector(lua,table,"scale",&value->scale);
}

static bool parse_bones(lua_State* lua,int table,PEAnimation* animation)
{
	lua_getfield(lua,table,"bones");
	bool ok=lua_istable(lua,-1) && lua_rawlen(lua,-1)>0 && lua_rawlen(lua,-1)<=PE_ANIMATION_BONES;
	if (!ok) { lua_pop(lua,1); return false; }
	animation->boneCount=(int)lua_rawlen(lua,-1);
	for (int b=0;b<animation->boneCount && ok;b++)
	{
		lua_rawgeti(lua,-1,b+1); int parent=0;
		ok=lua_istable(lua,-1) && pose(lua,lua_gettop(lua),&animation->bones[b].bind);
		if (ok) ok=integer_field(lua,lua_gettop(lua),"parent",0,animation->boneCount,&parent);
		animation->bones[b].parent=parent-1;
		lua_pop(lua,1);
	}
	lua_pop(lua,1); return ok;
}

static bool parse_track(lua_State* lua,int table,PEAnimationTrack* track,unsigned int* total)
{
	if (lua_isnil(lua,table)) return true;
	if (!lua_istable(lua,table) || lua_rawlen(lua,table)>PE_ANIMATION_KEYS) return false;
	track->count=(int)lua_rawlen(lua,table); *total+=track->count;
	if (*total>65536) return false;
	if (!track->count) return true;
	track->keys=calloc(track->count,sizeof(PEAnimationKey));
	if (!track->keys) return false;
	for (int k=0;k<track->count;k++)
	{
		lua_rawgeti(lua,table,k+1); int key=lua_gettop(lua);
		bool ok=pose(lua,key,&track->keys[k].pose) && Sandbox_Number(lua,key,"time",&track->keys[k].time);
		lua_getfield(lua,key,"easing");
		if (!lua_isnil(lua,-1)) ok=ok && lua_isinteger(lua,-1) && lua_tointeger(lua,-1)>=0 && lua_tointeger(lua,-1)<=3;
		track->keys[k].easing=lua_isinteger(lua,-1) ? (int)lua_tointeger(lua,-1) : 0;
		lua_pop(lua,2); if (!ok) return false;
	}
	return true;
}

static bool parse_clip(lua_State* lua,int table,PEAnimation* animation,int index,unsigned int* total)
{
	PEAnimationClip* clip=&animation->clips[index];
	if (!lua_istable(lua,table) || !Sandbox_Number(lua,table,"duration",&clip->duration)) return false;
	lua_getfield(lua,table,"name"); size_t length=0;
	const char* name=lua_type(lua,-1)==LUA_TSTRING ? lua_tolstring(lua,-1,&length) : NULL;
	bool ok=name && length>0 && length<sizeof(clip->name) && strlen(name)==length;
	if (ok) memcpy(clip->name,name,length+1);
	lua_pop(lua,1); if (!ok) return false;
	clip->tracks=calloc(animation->boneCount,sizeof(PEAnimationTrack));
	if (!clip->tracks) return false;
	lua_getfield(lua,table,"tracks"); int tracks=lua_gettop(lua);
	ok=lua_istable(lua,tracks) && lua_rawlen(lua,tracks)<=(size_t)animation->boneCount;
	for (int b=0;b<animation->boneCount && ok;b++)
	{
		lua_rawgeti(lua,tracks,b+1); ok=parse_track(lua,lua_gettop(lua),&clip->tracks[b],total); lua_pop(lua,1);
	}
	lua_pop(lua,1);
	lua_getfield(lua,table,"events"); int events=lua_gettop(lua);
	if (ok && !lua_isnil(lua,events))
	{
		ok=lua_istable(lua,events) && lua_rawlen(lua,events)<=PE_ANIMATION_EVENTS;
		if (ok) clip->eventCount=(int)lua_rawlen(lua,events);
		if (ok && clip->eventCount) { clip->events=calloc(clip->eventCount,sizeof(PEAnimationEvent)); ok=clip->events!=NULL; }
		for (int e=0;e<clip->eventCount && ok;e++)
		{
			lua_rawgeti(lua,events,e+1); int entry=lua_gettop(lua),type=0,value=0;
			ok=lua_istable(lua,entry) && Sandbox_Number(lua,entry,"time",&clip->events[e].time) &&
				integer_field(lua,entry,"type",0,PE_ANIM_PAUSE,&type) && integer_field(lua,entry,"value",0,255,&value);
			clip->events[e].type=(uint8_t)type; clip->events[e].value=(uint8_t)value; lua_pop(lua,1);
		}
	}
	lua_pop(lua,1); return ok;
}

static bool definition(lua_State* lua,SandboxActor* actor,PEAnimation* animation)
{
	if (!lua_istable(lua,2) || !parse_bones(lua,2,animation)) return false;
	lua_getfield(lua,2,"clips"); int clips=lua_gettop(lua);
	bool ok=lua_istable(lua,clips) && lua_rawlen(lua,clips)>0 && lua_rawlen(lua,clips)<=PE_ANIMATION_CLIPS;
	if (!ok) { lua_pop(lua,1); return false; }
	animation->clipCount=(int)lua_rawlen(lua,clips); unsigned int total=0;
	for (int c=0;c<animation->clipCount && ok;c++)
	{
		lua_rawgeti(lua,clips,c+1); ok=parse_clip(lua,lua_gettop(lua),animation,c,&total); lua_pop(lua,1);
	}
	lua_pop(lua,1); if (!ok) return false;
	const PEModel* model=&gWorld.models[actor->model];
	for (int m=0;m<model->meshCount;m++) animation->vertexCount+=model->meshes[m].vertexCount;
	if (!animation->vertexCount || animation->vertexCount>PE_ANIMATION_VERTICES) return false;
	animation->joints=calloc(animation->vertexCount,sizeof(uint16_t));
	if (!animation->joints) return false;
	lua_getfield(lua,2,"joints"); int joints=lua_gettop(lua);
	if (lua_isnil(lua,joints)) { lua_pop(lua,1); return true; }
	ok=lua_istable(lua,joints) && lua_rawlen(lua,joints)==animation->vertexCount;
	for (uint32_t v=0;v<animation->vertexCount && ok;v++)
	{
		lua_rawgeti(lua,joints,v+1); lua_Integer joint=lua_isinteger(lua,-1) ? lua_tointeger(lua,-1) : 0;
		ok=joint>0 && joint<=animation->boneCount; animation->joints[v]=(uint16_t)(joint-1); lua_pop(lua,1);
	}
	lua_pop(lua,1); return ok;
}

static int define_animation(lua_State* lua)
{
	SandboxActor* actor=Sandbox_LuaActor(lua,1); PEAnimation animation={0}; char error[256]={0};
	bool ok=actor && actor->model>=0 && Sandbox_MutationAllowed(lua) && definition(lua,actor,&animation) &&
		Sandbox_AnimationAttach(actor,&animation,error,sizeof(error));
	PEAnimation_Dispose(&animation);
	return Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Animation requires a model actor, callback, bones, named clips and ordered transform keyframes");
}

static int skeleton(lua_State* lua)
{
	SandboxActor* actor=Sandbox_LuaActor(lua,1); char resolved[1024],error[256]={0}; size_t length=0;
	const char* path=lua_type(lua,2)==LUA_TSTRING ? lua_tolstring(lua,2,&length) : NULL;
	bool allowed=path && length>0 && length<sizeof(resolved) && strlen(path)==length && Sandbox_ResolveAsset(path,resolved,sizeof(resolved)) &&
		(gSession.packaged ? PEAssets_ResourcePathAllowedInRoot(resolved,gSession.package.root) : PEAssets_ResourcePathAllowed(resolved,gWorld.assetPath));
	bool ok=actor && Sandbox_MutationAllowed(lua) && allowed && Sandbox_AnimationLoad(actor,resolved,error,sizeof(error));
	return Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Skeleton requires a model actor, callback and allowed skeleton resource path");
}

static int play(lua_State* lua)
{
	SandboxActor* actor=Sandbox_LuaActor(lua,1); float speed=1,blend=0; bool loop=true,morph=false,valid=true;
	if (!lua_isnoneornil(lua,3))
	{
		valid=lua_istable(lua,3);
		if (valid)
		{
			lua_getfield(lua,3,"speed"); if (!lua_isnil(lua,-1)) valid=Sandbox_Number(lua,3,"speed",&speed); lua_pop(lua,1);
			lua_getfield(lua,3,"blend"); if (!lua_isnil(lua,-1)) valid=valid && Sandbox_Number(lua,3,"blend",&blend); lua_pop(lua,1);
			lua_getfield(lua,3,"loop"); if (!lua_isnil(lua,-1)) { valid=valid && lua_isboolean(lua,-1); loop=lua_toboolean(lua,-1); } lua_pop(lua,1);
			lua_getfield(lua,3,"morph"); if (!lua_isnil(lua,-1)) { valid=valid && lua_isboolean(lua,-1); morph=lua_toboolean(lua,-1); } lua_pop(lua,1);
		}
	}
	lua_Integer clip=lua_isinteger(lua,2) ? lua_tointeger(lua,2) : 0;
	bool ok=actor && valid && Sandbox_MutationAllowed(lua) && clip>0 && clip<=PE_ANIMATION_CLIPS && Sandbox_AnimationPlay(actor,(int)clip-1,loop,speed,blend) && Sandbox_AnimationMorph(actor,morph);
	return Sandbox_Result(lua,ok,ok ? "" : "Playback requires a model actor with animation, 1-based clip, loop boolean, speed 0..100 and blend seconds 0..60");
}

static int stop(lua_State* lua)
{
	SandboxActor* actor=Sandbox_LuaActor(lua,1); bool ok=actor && Sandbox_MutationAllowed(lua) && Sandbox_AnimationInfo(actor,NULL);
	if (ok) Sandbox_AnimationStop(actor);
	return Sandbox_Result(lua,ok,ok ? "" : "Stop requires an animated actor and callback");
}

static int info(lua_State* lua)
{
	const PEAnimation* animation=NULL; SandboxActor* actor=Sandbox_LuaActor(lua,1);
	const PEAnimationPlayer* player=actor ? Sandbox_AnimationInfo(actor,&animation) : NULL;
	if (!player) { lua_pushnil(lua); return 1; }
	lua_createtable(lua,0,7);
	lua_pushinteger(lua,player->clip+1); lua_setfield(lua,-2,"clip");
	lua_pushnumber(lua,player->time); lua_setfield(lua,-2,"time");
	lua_pushboolean(lua,player->playing); lua_setfield(lua,-2,"playing");
	lua_pushboolean(lua,player->loop); lua_setfield(lua,-2,"loop");
	lua_pushboolean(lua,player->morph); lua_setfield(lua,-2,"morph");
	lua_pushnumber(lua,player->speed); lua_setfield(lua,-2,"speed");
	lua_pushinteger(lua,animation->boneCount); lua_setfield(lua,-2,"bones");
	lua_createtable(lua,animation->clipCount,0);
	for (int c=0;c<animation->clipCount;c++)
	{
		lua_createtable(lua,0,2); lua_pushstring(lua,animation->clips[c].name); lua_setfield(lua,-2,"name");
		lua_pushnumber(lua,animation->clips[c].duration); lua_setfield(lua,-2,"duration"); lua_rawseti(lua,-2,c+1);
	}
	lua_setfield(lua,-2,"clips"); return 1;
}

void Sandbox_AddAnimationModule(lua_State* lua)
{
	Sandbox_AddAnimationEventModule(lua);
	lua_pushcfunction(lua,define_animation); lua_setfield(lua,-2,"defineAnimation");
	lua_pushcfunction(lua,skeleton); lua_setfield(lua,-2,"skeleton");
	lua_pushcfunction(lua,play); lua_setfield(lua,-2,"playAnimation");
	lua_pushcfunction(lua,stop); lua_setfield(lua,-2,"stopAnimation");
	lua_pushcfunction(lua,info); lua_setfield(lua,-2,"animationInfo");
}
