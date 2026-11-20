#include "input.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static void key(SDL_EventType type,SDL_Scancode code)
{
	SDL_Event event={0}; event.type=type; event.key.scancode=code;
	Sandbox_InputEvent(&event);
}

int main(void)
{
	SandboxInputBinding movement={.axis=SDL_GAMEPAD_AXIS_LEFTX,.deadzone=.2f,.scale=1,
		.keys={SDL_SCANCODE_D},.negativeKeys={SDL_SCANCODE_A},.keyCount=1,.negativeKeyCount=1};
	assert(Sandbox_InputBind("move",&movement));
	key(SDL_EVENT_KEY_DOWN,SDL_SCANCODE_D); Sandbox_InputStep();
	SandboxInputState state=Sandbox_InputRead("move"); assert(state.value==1 && state.held && state.pressed && !state.released);
	Sandbox_InputStep(); state=Sandbox_InputRead("move"); assert(state.held && !state.pressed);
	key(SDL_EVENT_KEY_UP,SDL_SCANCODE_D); Sandbox_InputStep(); assert(Sandbox_InputRead("move").released);
	Sandbox_InputStep(); assert(!Sandbox_InputRead("move").released);
	key(SDL_EVENT_KEY_DOWN,SDL_SCANCODE_D); key(SDL_EVENT_KEY_UP,SDL_SCANCODE_D); Sandbox_InputStep();
	state=Sandbox_InputRead("move"); assert(state.pressed && state.released && !state.held);
	key(SDL_EVENT_KEY_DOWN,SDL_SCANCODE_A); key(SDL_EVENT_KEY_DOWN,SDL_SCANCODE_D); Sandbox_InputStep(); assert(Sandbox_InputRead("move").value==0);
	Sandbox_InputCapture(true); Sandbox_InputStep(); assert(!Sandbox_InputRead("move").held);
	key(SDL_EVENT_KEY_DOWN,SDL_SCANCODE_D); Sandbox_InputCapture(false); Sandbox_InputStep(); assert(!Sandbox_InputRead("move").held);
	SDL_Event event={0}; event.type=SDL_EVENT_GAMEPAD_AXIS_MOTION; event.gaxis.which=42; event.gaxis.axis=SDL_GAMEPAD_AXIS_LEFTX; event.gaxis.value=16384;
	Sandbox_InputEvent(&event); Sandbox_InputStep(); state=Sandbox_InputRead("move"); assert(state.value>.37f && state.value<.38f);
	event.gaxis.value=100; Sandbox_InputEvent(&event); Sandbox_InputStep(); assert(Sandbox_InputRead("move").value==0);
	event.gaxis.value=-32768; Sandbox_InputEvent(&event); Sandbox_InputStep(); assert(Sandbox_InputRead("move").value==-1);
	event.type=SDL_EVENT_GAMEPAD_REMOVED; event.gdevice.which=42; Sandbox_InputEvent(&event); Sandbox_InputStep(); assert(Sandbox_InputRead("move").released);
	SandboxInputBinding jump={.axis=SDL_GAMEPAD_AXIS_INVALID,.deadzone=.15f,.scale=1,.buttons={SDL_GAMEPAD_BUTTON_SOUTH},.buttonCount=1};
	assert(Sandbox_InputBind("jump",&jump));
	event.type=SDL_EVENT_GAMEPAD_BUTTON_DOWN; event.gbutton.which=17; event.gbutton.button=SDL_GAMEPAD_BUTTON_SOUTH;
	Sandbox_InputEvent(&event); Sandbox_InputStep(); assert(Sandbox_InputRead("jump").pressed);
	event.gbutton.which=18; Sandbox_InputEvent(&event); Sandbox_InputStep(); assert(Sandbox_InputRead("jump").held && !Sandbox_InputRead("jump").pressed);
	assert(Sandbox_InputBindPlayer(1,"jump",&jump)); assert(Sandbox_InputPlayer(1,false,18));
	Sandbox_InputStep(); assert(Sandbox_InputReadPlayer(1,"jump").held);
	event.type=SDL_EVENT_GAMEPAD_REMOVED; event.gdevice.which=17; Sandbox_InputEvent(&event); Sandbox_InputStep(); assert(Sandbox_InputRead("jump").released);
	assert(Sandbox_InputReadPlayer(1,"jump").held);
	event.gdevice.which=18; Sandbox_InputEvent(&event); Sandbox_InputStep(); assert(Sandbox_InputReadPlayer(1,"jump").released);
	assert(Sandbox_InputBindPlayer(1,"move",&movement));
	key(SDL_EVENT_KEY_DOWN,SDL_SCANCODE_D); Sandbox_InputStep(); assert(!Sandbox_InputReadPlayer(1,"move").held);
	assert(Sandbox_InputPlayer(1,true,0)); Sandbox_InputStep(); assert(Sandbox_InputReadPlayer(1,"move").held);
	for (int player=2;player<4;player++)
	{
		assert(Sandbox_InputBindPlayer(player,"move",&movement));
		assert(Sandbox_InputPlayer(player,true,0));
	}
	Sandbox_InputStep(); assert(Sandbox_InputReadPlayer(2,"move").held && Sandbox_InputReadPlayer(3,"move").held);
	assert(!Sandbox_InputPlayer(4,true,0)); assert(!Sandbox_InputPlayer(0,false,123456));
	event.type=SDL_EVENT_MOUSE_MOTION; event.motion.x=123; event.motion.y=81; event.motion.xrel=4; event.motion.yrel=-3; Sandbox_InputEvent(&event);
	event.type=SDL_EVENT_MOUSE_BUTTON_DOWN; event.button.button=1; event.button.x=123; event.button.y=81; Sandbox_InputEvent(&event);
	event.type=SDL_EVENT_MOUSE_BUTTON_UP; Sandbox_InputEvent(&event);
	event.type=SDL_EVENT_MOUSE_WHEEL; event.wheel.x=2; event.wheel.y=-1; Sandbox_InputEvent(&event);
	Sandbox_InputStep(); SandboxPointerState pointer=Sandbox_InputPointer(0);
	assert(pointer.x==123 && pointer.y==81 && pointer.dx==4 && pointer.dy==-3 && pointer.pressed==1 && pointer.released==1 && !pointer.buttons && pointer.wheelX==2 && pointer.wheelY==-1);
	Sandbox_InputStep(); pointer=Sandbox_InputPointer(0); assert(!pointer.dx && !pointer.pressed && !pointer.released && !pointer.wheelY);
	key(SDL_EVENT_KEY_UP,SDL_SCANCODE_D); key(SDL_EVENT_KEY_DOWN,SDL_SCANCODE_D);
	Sandbox_InputCapture(true); Sandbox_InputStep(); assert(!Sandbox_InputRead("move").pressed);
	Sandbox_InputCapture(false);
	key(SDL_EVENT_KEY_DOWN,SDL_SCANCODE_D); Sandbox_InputStep();
	event.type=SDL_EVENT_WINDOW_FOCUS_LOST; Sandbox_InputEvent(&event); Sandbox_InputCapture(false); Sandbox_InputStep(); assert(!Sandbox_InputRead("move").held);
	key(SDL_EVENT_KEY_DOWN,SDL_SCANCODE_D); event.type=SDL_EVENT_WINDOW_FOCUS_GAINED; Sandbox_InputEvent(&event); Sandbox_InputStep(); assert(!Sandbox_InputRead("move").held);
	Sandbox_InputReset(); assert(!Sandbox_InputRead("move").held);
	SandboxInputBinding invalid=movement; invalid.deadzone=1; assert(!Sandbox_InputBind("bad",&invalid));
	invalid=movement; invalid.keyCount=9; assert(!Sandbox_InputBind("bad",&invalid));
	invalid=movement; invalid.axis=SDL_GAMEPAD_AXIS_COUNT; assert(!Sandbox_InputBind("bad",&invalid));
	for (int i=0;i<SANDBOX_INPUT_BINDINGS;i++) { char name[64]; snprintf(name,sizeof(name),"action%d",i); assert(Sandbox_InputBind(name,&movement)); }
	assert(!Sandbox_InputBind("overflow",&movement));
	assert(Sandbox_InputBind("action0",&movement));
	Sandbox_InputShutdown(); return 0;
}
