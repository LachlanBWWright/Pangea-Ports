#include "sandbox.h"
#include "input.h"
#include <lua.h>
#include <lauxlib.h>
#include <math.h>
#include <string.h>

static int player_index(lua_State* lua,int index,bool optional)
{
	if (optional && lua_isnoneornil(lua,index)) return 0;
	if (!lua_isinteger(lua,index)) return -1;
	lua_Integer player=lua_tointeger(lua,index);
	return player>=1 && player<=SANDBOX_INPUT_PLAYERS ? (int)player-1 : -1;
}

static SDL_GamepadButton semantic_button(const char* name)
{
	if (!strcmp(name,"south")) return SDL_GAMEPAD_BUTTON_SOUTH;
	if (!strcmp(name,"east")) return SDL_GAMEPAD_BUTTON_EAST;
	if (!strcmp(name,"west")) return SDL_GAMEPAD_BUTTON_WEST;
	if (!strcmp(name,"north")) return SDL_GAMEPAD_BUTTON_NORTH;
	return SDL_GetGamepadButtonFromString(name);
}

static SDL_GamepadAxis semantic_axis(const char* name)
{
	static const char* names[]={"leftx","lefty","rightx","righty","lefttrigger","righttrigger"};
	static const SDL_GamepadAxis axes[]={SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_LEFTY,SDL_GAMEPAD_AXIS_RIGHTX,SDL_GAMEPAD_AXIS_RIGHTY,SDL_GAMEPAD_AXIS_LEFT_TRIGGER,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};
	for (int i=0;i<6;i++) if (!strcmp(name,names[i])) return axes[i];
	return SDL_GAMEPAD_AXIS_INVALID;
}

static bool names(lua_State* lua,const char* field,SandboxInputBinding* binding)
{
	lua_getfield(lua,2,field);
	if (lua_isnil(lua,-1)) { lua_pop(lua,1); return true; }
	bool valid=lua_istable(lua,-1) && lua_rawlen(lua,-1)<=SANDBOX_INPUT_SOURCES;
	int count=valid ? (int)lua_rawlen(lua,-1) : 0;
	for (int i=0;i<count;i++)
	{
		lua_rawgeti(lua,-1,i+1);
		size_t length=0;
		const char* name=lua_type(lua,-1)==LUA_TSTRING ? lua_tolstring(lua,-1,&length) : NULL;
		if (!name || strlen(name)!=length) valid=false;
		else if (!strcmp(field,"buttons"))
		{
			SDL_GamepadButton button=semantic_button(name);
			if (button==SDL_GAMEPAD_BUTTON_INVALID) valid=false;
			binding->buttons[binding->buttonCount++]=button;
		}
		else
		{
			SDL_Scancode key=SDL_GetScancodeFromName(name);
			if (key==SDL_SCANCODE_UNKNOWN) valid=false;
			if (!strcmp(field,"negativeKeys")) binding->negativeKeys[binding->negativeKeyCount++]=key;
			else binding->keys[binding->keyCount++]=key;
		}
		lua_pop(lua,1);
	}
	lua_pop(lua,1); return valid;
}

static bool number(lua_State* lua,const char* field,float* target)
{
	lua_getfield(lua,2,field);
	bool valid=lua_isnil(lua,-1) || (lua_type(lua,-1)==LUA_TNUMBER && isfinite(lua_tonumber(lua,-1)));
	if (valid && !lua_isnil(lua,-1)) *target=(float)lua_tonumber(lua,-1);
	lua_pop(lua,1); return valid;
}

static int bind(lua_State* lua)
{
	size_t length=0;
	const char* name=lua_type(lua,1)==LUA_TSTRING ? lua_tolstring(lua,1,&length) : NULL;
	SandboxInputBinding binding={.axis=SDL_GAMEPAD_AXIS_INVALID,.deadzone=.15f,.scale=1};
	bool valid=Sandbox_MutationAllowed(lua) && name && length>0 && length<64 && strlen(name)==length && lua_istable(lua,2);
	if (valid) valid=names(lua,"keys",&binding) && names(lua,"negativeKeys",&binding) && names(lua,"buttons",&binding) && number(lua,"deadzone",&binding.deadzone) && number(lua,"scale",&binding.scale);
	if (valid)
	{
		lua_getfield(lua,2,"axis");
		if (!lua_isnil(lua,-1))
		{
			size_t axisLength=0;
			const char* axis=lua_type(lua,-1)==LUA_TSTRING ? lua_tolstring(lua,-1,&axisLength) : NULL;
			valid=axis && strlen(axis)==axisLength;
			if (valid) { binding.axis=semantic_axis(axis); valid=binding.axis!=SDL_GAMEPAD_AXIS_INVALID; }
		}
		lua_pop(lua,1);
	}
	int player=player_index(lua,3,true);
	if (valid) valid=Sandbox_InputBindPlayer(player,name,&binding);
	return Sandbox_Result(lua,valid,"Input requires callback context, a name under 64 bytes, up to 8 valid sources per list, deadzone 0..<1 and nonzero scale -1..1 (64 actions maximum)");
}

static int read(lua_State* lua)
{
	const char* name=lua_type(lua,1)==LUA_TSTRING ? lua_tostring(lua,1) : NULL;
	int player=player_index(lua,2,true);
	SandboxInputState state=Sandbox_InputReadPlayer(player,name);
	lua_createtable(lua,0,4);
	lua_pushnumber(lua,state.value); lua_setfield(lua,-2,"value");
	lua_pushboolean(lua,state.held); lua_setfield(lua,-2,"held");
	lua_pushboolean(lua,state.pressed); lua_setfield(lua,-2,"pressed");
	lua_pushboolean(lua,state.released); lua_setfield(lua,-2,"released");
	return 1;
}

static int configure_player(lua_State* lua)
{
	bool valid=Sandbox_MutationAllowed(lua) && lua_isinteger(lua,1) && lua_istable(lua,2);
	int player=player_index(lua,1,false);
	bool keyboard=false; SDL_JoystickID device=0;
	if (valid)
	{
		lua_getfield(lua,2,"keyboard"); valid=lua_isboolean(lua,-1); keyboard=lua_toboolean(lua,-1); lua_pop(lua,1);
		lua_getfield(lua,2,"gamepad");
		valid=valid && (lua_isnil(lua,-1) || (lua_isinteger(lua,-1) && lua_tointeger(lua,-1)>=0 && lua_tointeger(lua,-1)<=UINT32_MAX));
		if (valid && !lua_isnil(lua,-1)) device=(SDL_JoystickID)lua_tointeger(lua,-1);
		lua_pop(lua,1);
	}
	return Sandbox_Result(lua,valid && Sandbox_InputPlayer(player,keyboard,device),"Expected player 1..4 and {keyboard=boolean,gamepad=connected ID or 0}; a gamepad belongs to one player");
}

static int devices(lua_State* lua)
{
	SDL_JoystickID ids[8]; int count=Sandbox_InputDevices(ids,8); lua_createtable(lua,count,0);
	for (int i=0;i<count;i++) { lua_pushinteger(lua,ids[i]); lua_rawseti(lua,-2,i+1); }
	return 1;
}

static int pointer(lua_State* lua)
{
	int player=player_index(lua,1,true);
	SandboxPointerState state=Sandbox_InputPointer(player); lua_createtable(lua,0,10);
#define FIELD(name) lua_pushnumber(lua,state.name); lua_setfield(lua,-2,#name)
	FIELD(x); FIELD(y); FIELD(dx); FIELD(dy); FIELD(wheelX); FIELD(wheelY); FIELD(buttons); FIELD(pressed); FIELD(released);
#undef FIELD
	lua_pushboolean(lua,state.relative); lua_setfield(lua,-2,"relative"); return 1;
}

static int pointer_mode(lua_State* lua)
{
	bool valid=Sandbox_MutationAllowed(lua) && lua_isboolean(lua,1);
	return Sandbox_Result(lua,valid && Sandbox_InputPointerMode(gWorld.window,lua_toboolean(lua,1)),"Relative pointer mode requires a graphical window and boolean");
}

void Sandbox_AddInputModule(lua_State* lua)
{
	lua_pushcfunction(lua,bind); lua_setfield(lua,-2,"bindInput");
	lua_pushcfunction(lua,read); lua_setfield(lua,-2,"input");
	lua_pushcfunction(lua,configure_player); lua_setfield(lua,-2,"inputPlayer");
	lua_pushcfunction(lua,devices); lua_setfield(lua,-2,"inputDevices");
	lua_pushcfunction(lua,pointer); lua_setfield(lua,-2,"pointer");
	lua_pushcfunction(lua,pointer_mode); lua_setfield(lua,-2,"pointerMode");
}
