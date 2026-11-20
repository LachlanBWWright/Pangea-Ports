#include "sandbox.h"
#include "audio.h"
#include <lua.h>
#include <math.h>
#include <string.h>

static SandboxAudioHandle audio_id(lua_State* lua,int index)
{ return lua_isinteger(lua,index) && lua_tointeger(lua,index)>0 ? (SandboxAudioHandle)lua_tointeger(lua,index) : 0; }

static int load(lua_State* lua)
{
	size_t length=0; char path[1024],error[256]={0}; SandboxAudioHandle id=0;
	const char* source=lua_type(lua,1)==LUA_TSTRING ? lua_tolstring(lua,1,&length) : NULL;
	bool ok=Sandbox_MutationAllowed(lua) && source && length>0 && length<sizeof(path) && strlen(source)==length &&
		Sandbox_ResolveAsset(source,path,sizeof(path)) && Sandbox_AudioLoad(path,&id,error,sizeof(error));
	Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Sound requires an allowed WAV, AIFF/AIFC or MP3 path and callback context");
	if (ok) { lua_pushinteger(lua,(lua_Integer)id); lua_setfield(lua,-2,"id"); }
	return 1;
}

static int play(lua_State* lua)
{
	char error[256]={0}; SandboxAudioHandle id=0;
	bool valid=lua_isnoneornil(lua,2) || lua_type(lua,2)==LUA_TNUMBER;
	float volume=lua_isnoneornil(lua,2) ? 1 : (float)lua_tonumber(lua,2);
	valid=valid && (lua_isnoneornil(lua,3) || lua_type(lua,3)==LUA_TBOOLEAN);
	bool ok=Sandbox_MutationAllowed(lua) && valid && Sandbox_AudioPlay(audio_id(lua,1),volume,lua_toboolean(lua,3),&id,error,sizeof(error));
	Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Playback requires a sound ID, volume and optional loop boolean");
	if (ok) { lua_pushinteger(lua,(lua_Integer)id); lua_setfield(lua,-2,"id"); }
	return 1;
}

static int tone(lua_State* lua)
{
	char error[256]={0}; SandboxAudioHandle id=0;
	size_t length=0;
	const char* waveform=lua_isnoneornil(lua,3) ? "sine" : lua_type(lua,3)==LUA_TSTRING ? lua_tolstring(lua,3,&length) : NULL;
	if (!lua_isnoneornil(lua,3) && waveform && strlen(waveform)!=length) waveform=NULL;
	bool ok=Sandbox_MutationAllowed(lua) && lua_type(lua,1)==LUA_TNUMBER && lua_type(lua,2)==LUA_TNUMBER &&
		Sandbox_AudioTone((float)lua_tonumber(lua,1),(float)lua_tonumber(lua,2),waveform,&id,error,sizeof(error));
	Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Tone requires frequency, duration and optional waveform");
	if (ok) { lua_pushinteger(lua,(lua_Integer)id); lua_setfield(lua,-2,"id"); }
	return 1;
}

static int stop(lua_State* lua)
{ return Sandbox_Result(lua,Sandbox_MutationAllowed(lua) && Sandbox_AudioStop(audio_id(lua,1)),"Stop requires a current voice ID and callback context"); }
static int release(lua_State* lua)
{ return Sandbox_Result(lua,Sandbox_MutationAllowed(lua) && Sandbox_AudioRelease(audio_id(lua,1)),"Release requires a current sound ID and callback context"); }
static int volume(lua_State* lua)
{
	bool ok=Sandbox_MutationAllowed(lua) && lua_type(lua,2)==LUA_TNUMBER && Sandbox_AudioVolume(audio_id(lua,1),(float)lua_tonumber(lua,2));
	return Sandbox_Result(lua,ok,"Volume requires a current voice ID and number in 0..1");
}
static int playing(lua_State* lua)
{ lua_pushboolean(lua,Sandbox_AudioPlaying(audio_id(lua,1))); return 1; }

static bool vector(lua_State* lua,int index,float output[3])
{
	if (lua_type(lua,index)!=LUA_TTABLE) return false;
	const char* fields[]={"x","y","z"};
	for (int i=0;i<3;i++)
	{
		lua_getfield(lua,index,fields[i]); bool ok=lua_type(lua,-1)==LUA_TNUMBER;
		output[i]=(float)lua_tonumber(lua,-1); lua_pop(lua,1);
		if (!ok || !isfinite(output[i])) return false;
	}
	return true;
}

static int listener(lua_State* lua)
{
	float position[3],forward[3],up[3];
	bool enabled=lua_isnoneornil(lua,5) || lua_toboolean(lua,5);
	bool valid=lua_isinteger(lua,1) && (lua_isnoneornil(lua,5) || lua_type(lua,5)==LUA_TBOOLEAN);
	valid=valid && (!enabled || (vector(lua,2,position) && vector(lua,3,forward) && vector(lua,4,up)));
	bool ok=Sandbox_MutationAllowed(lua) && valid && lua_tointeger(lua,1)>=1 && lua_tointeger(lua,1)<=4 &&
		Sandbox_AudioListener((int)lua_tointeger(lua,1)-1,position,forward,up,enabled);
	return Sandbox_Result(lua,ok,"Listener requires slot 1..4, position, forward, up and optional enabled boolean");
}

static int spatial(lua_State* lua)
{
	float position[3];
	bool ok=Sandbox_MutationAllowed(lua) && vector(lua,2,position) && lua_type(lua,3)==LUA_TNUMBER && lua_type(lua,4)==LUA_TNUMBER &&
		Sandbox_AudioSpatial(audio_id(lua,1),position,(float)lua_tonumber(lua,3),(float)lua_tonumber(lua,4));
	return Sandbox_Result(lua,ok,"Spatial sound requires a current voice, position and 0 <= minimum < maximum distance");
}

static int rate(lua_State* lua)
{
	return Sandbox_Result(lua,Sandbox_MutationAllowed(lua) && lua_type(lua,2)==LUA_TNUMBER &&
		Sandbox_AudioRate(audio_id(lua,1),(float)lua_tonumber(lua,2)),"Rate requires a current voice and multiplier in 0.125..8");
}

static int music(lua_State* lua)
{
	size_t length=0; char path[1024],error[256]={0}; SandboxAudioHandle id=0;
	const char* source=lua_type(lua,1)==LUA_TSTRING ? lua_tolstring(lua,1,&length) : NULL;
	float volume=lua_isnoneornil(lua,2) ? 1 : (float)lua_tonumber(lua,2);
	bool valid=(lua_isnoneornil(lua,2) || lua_type(lua,2)==LUA_TNUMBER) && (lua_isnoneornil(lua,3) || lua_type(lua,3)==LUA_TBOOLEAN);
	bool ok=Sandbox_MutationAllowed(lua) && valid && source && length>0 && length<sizeof(path) && strlen(source)==length &&
		Sandbox_ResolveAsset(source,path,sizeof(path)) && Sandbox_AudioMusic(path,volume,lua_isnoneornil(lua,3) || lua_toboolean(lua,3),&id,error,sizeof(error));
	Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Music requires an allowed MP3 path, optional volume and loop boolean");
	if (ok) { lua_pushinteger(lua,(lua_Integer)id); lua_setfield(lua,-2,"id"); }
	return 1;
}

void Sandbox_AddAudioModule(lua_State* lua)
{
	lua_pushcfunction(lua,load); lua_setfield(lua,-2,"sound");
	lua_pushcfunction(lua,tone); lua_setfield(lua,-2,"tone");
	lua_pushcfunction(lua,play); lua_setfield(lua,-2,"playSound");
	lua_pushcfunction(lua,stop); lua_setfield(lua,-2,"stopSound");
	lua_pushcfunction(lua,release); lua_setfield(lua,-2,"releaseSound");
	lua_pushcfunction(lua,volume); lua_setfield(lua,-2,"soundVolume");
	lua_pushcfunction(lua,playing); lua_setfield(lua,-2,"soundPlaying");
	lua_pushcfunction(lua,listener); lua_setfield(lua,-2,"listener");
	lua_pushcfunction(lua,spatial); lua_setfield(lua,-2,"spatialSound");
	lua_pushcfunction(lua,rate); lua_setfield(lua,-2,"soundRate");
	lua_pushcfunction(lua,music); lua_setfield(lua,-2,"music");
}
