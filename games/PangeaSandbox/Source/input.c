#include "input.h"
#include <math.h>
#include <string.h>

typedef struct
{
	char name[64];
	SandboxInputBinding binding;
	SandboxInputState state;
	float pendingValue;
	bool pendingPressed,pendingReleased;
} Action;
typedef struct
{
	SDL_JoystickID id;
	SDL_Gamepad* handle;
	bool buttons[SDL_GAMEPAD_BUTTON_COUNT];
	float axes[SDL_GAMEPAD_AXIS_COUNT];
} Pad;
static Action actions[SANDBOX_INPUT_PLAYERS][SANDBOX_INPUT_BINDINGS];
static Pad pads[8];
static bool keys[SDL_SCANCODE_COUNT],captured;
static bool focused=true;
static int count[SANDBOX_INPUT_PLAYERS];
static bool keyboardPlayers[SANDBOX_INPUT_PLAYERS]={true};
static SDL_JoystickID playerPads[SANDBOX_INPUT_PLAYERS];
static bool autoAssign=true;
static SandboxPointerState pointer,pendingPointer;

static Action* find(int player,const char* name)
{
	if (!name || player<0 || player>=SANDBOX_INPUT_PLAYERS) return NULL;
	for (int i=0;i<count[player];i++) if (!strcmp(actions[player][i].name,name)) return &actions[player][i];
	return NULL;
}

static float value(int player,const SandboxInputBinding* binding)
{
	if (captured || !focused) return 0;
	bool positive=false,negative=false;
	for (int i=0;keyboardPlayers[player] && i<binding->keyCount;i++) positive=positive || keys[binding->keys[i]];
	for (int i=0;keyboardPlayers[player] && i<binding->negativeKeyCount;i++) negative=negative || keys[binding->negativeKeys[i]];
	float result=(positive ? 1.0f : 0)-(negative ? 1.0f : 0);
	for (int p=0;p<8;p++)
	{
		if (!pads[p].id || pads[p].id!=playerPads[player]) continue;
		for (int b=0;b<binding->buttonCount;b++) if (pads[p].buttons[binding->buttons[b]]) result=1;
		if (binding->axis==SDL_GAMEPAD_AXIS_INVALID) continue;
		float analog=pads[p].axes[binding->axis];
		float magnitude=fabsf(analog);
		analog=magnitude<=binding->deadzone ? 0 : copysignf((magnitude-binding->deadzone)/(1-binding->deadzone),analog);
		if (fabsf(analog)>fabsf(result)) result=analog;
	}
	return fmaxf(-1,fminf(1,result*binding->scale));
}

static void refresh(void)
{
	for (int player=0;player<SANDBOX_INPUT_PLAYERS;player++) for (int i=0;i<count[player];i++)
	{
		Action* action=&actions[player][i];
		float next=value(player,&action->binding);
		if (next!=0 && action->pendingValue==0) action->pendingPressed=true;
		if (next==0 && action->pendingValue!=0) action->pendingReleased=true;
		action->pendingValue=next;
	}
}

static void discard_presses(void)
{
	pendingPointer.pressed=0;
	pendingPointer.dx=pendingPointer.dy=pendingPointer.wheelX=pendingPointer.wheelY=0;
	for (int player=0;player<SANDBOX_INPUT_PLAYERS;player++) for (int i=0;i<count[player];i++) actions[player][i].pendingPressed=false;
}

bool Sandbox_InputBindPlayer(int player,const char* name,const SandboxInputBinding* binding)
{
	if (player<0 || player>=SANDBOX_INPUT_PLAYERS) return false;
	if (!name || !name[0] || strlen(name)>=64 || !binding) return false;
	if (binding->keyCount<0 || binding->keyCount>8 || binding->negativeKeyCount<0 || binding->negativeKeyCount>8 || binding->buttonCount<0 || binding->buttonCount>8) return false;
	if (!binding->keyCount && !binding->negativeKeyCount && !binding->buttonCount && binding->axis==SDL_GAMEPAD_AXIS_INVALID) return false;
	if (!isfinite(binding->deadzone) || binding->deadzone<0 || binding->deadzone>=1 || !isfinite(binding->scale) || fabsf(binding->scale)>1 || binding->scale==0) return false;
	if (binding->axis<SDL_GAMEPAD_AXIS_INVALID || binding->axis>=SDL_GAMEPAD_AXIS_COUNT) return false;
	for (int i=0;i<binding->keyCount;i++) if (binding->keys[i]<=SDL_SCANCODE_UNKNOWN || binding->keys[i]>=SDL_SCANCODE_COUNT) return false;
	for (int i=0;i<binding->negativeKeyCount;i++) if (binding->negativeKeys[i]<=SDL_SCANCODE_UNKNOWN || binding->negativeKeys[i]>=SDL_SCANCODE_COUNT) return false;
	for (int i=0;i<binding->buttonCount;i++) if (binding->buttons[i]<0 || binding->buttons[i]>=SDL_GAMEPAD_BUTTON_COUNT) return false;
	Action* action=find(player,name);
	if (!action && count[player]>=SANDBOX_INPUT_BINDINGS) return false;
	if (!action) { action=&actions[player][count[player]++]; SDL_strlcpy(action->name,name,sizeof(action->name)); }
	action->binding=*binding;
	refresh();
	return true;
}

bool Sandbox_InputBind(const char* name,const SandboxInputBinding* binding) { return Sandbox_InputBindPlayer(0,name,binding); }
SandboxInputState Sandbox_InputReadPlayer(int player,const char* name)
{
	Action* action=find(player,name);
	return action ? action->state : (SandboxInputState){0};
}
SandboxInputState Sandbox_InputRead(const char* name) { return Sandbox_InputReadPlayer(0,name); }

static Pad* pad(SDL_JoystickID id)
{
	if (!id) return NULL;
	for (int i=0;i<8;i++) if (pads[i].id==id) return &pads[i];
	for (int i=0;i<8;i++) if (!pads[i].id) { pads[i].id=id; if (autoAssign && !playerPads[0]) playerPads[0]=id; return &pads[i]; }
	return NULL;
}

void Sandbox_InputInit(void)
{
	int devices=0;
	SDL_JoystickID* ids=SDL_GetGamepads(&devices);
	for (int i=0;ids && i<devices && i<8;i++)
	{
		Pad* device=pad(ids[i]);
		if (device && !device->handle) device->handle=SDL_OpenGamepad(device->id);
	}
	SDL_free(ids);
}

void Sandbox_InputEvent(const SDL_Event* event)
{
	if (!event) return;
	if (event->type==SDL_EVENT_WINDOW_FOCUS_LOST)
	{
		focused=false; memset(keys,0,sizeof(keys));
		pendingPointer.released|=pendingPointer.buttons; pendingPointer.buttons=0;
		for (int i=0;i<8;i++) { memset(pads[i].buttons,0,sizeof(pads[i].buttons)); memset(pads[i].axes,0,sizeof(pads[i].axes)); }
		refresh(); discard_presses(); return;
	}
	if (event->type==SDL_EVENT_WINDOW_FOCUS_GAINED) { focused=true; return; }
	if (event->type==SDL_EVENT_KEY_DOWN || event->type==SDL_EVENT_KEY_UP)
	{
		SDL_Scancode code=event->key.scancode;
		if (code>SDL_SCANCODE_UNKNOWN && code<SDL_SCANCODE_COUNT) keys[code]=!captured && focused && event->type==SDL_EVENT_KEY_DOWN;
	}
	if (event->type==SDL_EVENT_GAMEPAD_ADDED)
	{
		Pad* device=pad(event->gdevice.which);
		if (device && !device->handle) device->handle=SDL_OpenGamepad(device->id);
	}
	if (event->type==SDL_EVENT_GAMEPAD_REMOVED)
	{
		Pad* device=pad(event->gdevice.which);
		if (device) { if (device->handle) SDL_CloseGamepad(device->handle); memset(device,0,sizeof(*device)); }
		for (int p=0;p<SANDBOX_INPUT_PLAYERS;p++) if (playerPads[p]==event->gdevice.which) playerPads[p]=0;
	}
	if (event->type==SDL_EVENT_GAMEPAD_BUTTON_DOWN || event->type==SDL_EVENT_GAMEPAD_BUTTON_UP)
	{
		Pad* device=pad(event->gbutton.which);
		if (device && event->gbutton.button<SDL_GAMEPAD_BUTTON_COUNT) device->buttons[event->gbutton.button]=!captured && focused && event->type==SDL_EVENT_GAMEPAD_BUTTON_DOWN;
	}
	if (event->type==SDL_EVENT_GAMEPAD_AXIS_MOTION)
	{
		Pad* device=pad(event->gaxis.which);
		if (device && event->gaxis.axis<SDL_GAMEPAD_AXIS_COUNT) device->axes[event->gaxis.axis]=captured || !focused ? 0 : event->gaxis.value/(event->gaxis.value<0 ? 32768.0f : 32767.0f);
	}
	if (event->type==SDL_EVENT_MOUSE_MOTION)
	{
		pendingPointer.x=event->motion.x; pendingPointer.y=event->motion.y;
		if (!captured && focused) { pendingPointer.dx+=event->motion.xrel; pendingPointer.dy+=event->motion.yrel; }
	}
	if (!captured && focused && event->type==SDL_EVENT_MOUSE_WHEEL) { pendingPointer.wheelX+=event->wheel.x; pendingPointer.wheelY+=event->wheel.y; }
	if ((event->type==SDL_EVENT_MOUSE_BUTTON_DOWN || event->type==SDL_EVENT_MOUSE_BUTTON_UP) && event->button.button>0 && event->button.button<=32)
	{
		unsigned mask=1u<<(event->button.button-1);
		pendingPointer.x=event->button.x; pendingPointer.y=event->button.y;
		if (event->type==SDL_EVENT_MOUSE_BUTTON_DOWN && !captured && focused) { pendingPointer.buttons|=mask; pendingPointer.pressed|=mask; }
		if (event->type==SDL_EVENT_MOUSE_BUTTON_UP) { pendingPointer.released|=pendingPointer.buttons&mask; pendingPointer.buttons&=~mask; }
	}
	refresh();
}

void Sandbox_InputCapture(bool next)
{
	if (captured==next) return;
	captured=next;
	if (next)
	{
		memset(keys,0,sizeof(keys));
		pendingPointer.released|=pendingPointer.buttons; pendingPointer.buttons=0;
		for (int i=0;i<8;i++) { memset(pads[i].buttons,0,sizeof(pads[i].buttons)); memset(pads[i].axes,0,sizeof(pads[i].axes)); }
		discard_presses();
	}
	refresh();
}

void Sandbox_InputStep(void)
{
	refresh();
	pointer=pendingPointer;
	pendingPointer.dx=pendingPointer.dy=pendingPointer.wheelX=pendingPointer.wheelY=0;
	pendingPointer.pressed=pendingPointer.released=0;
	for (int player=0;player<SANDBOX_INPUT_PLAYERS;player++) for (int i=0;i<count[player];i++)
	{
		Action* action=&actions[player][i];
		action->state=(SandboxInputState){action->pendingValue,action->pendingValue!=0,action->pendingPressed,action->pendingReleased};
		action->pendingPressed=action->pendingReleased=false;
	}
}

void Sandbox_InputReset(void)
{
	memset(actions,0,sizeof(actions)); memset(keys,0,sizeof(keys)); memset(count,0,sizeof(count));
	bool relative=pendingPointer.relative;
	pointer=(SandboxPointerState){.relative=relative}; pendingPointer=(SandboxPointerState){.relative=relative};
	for (int i=0;i<8;i++) { memset(pads[i].buttons,0,sizeof(pads[i].buttons)); memset(pads[i].axes,0,sizeof(pads[i].axes)); }
}

void Sandbox_InputShutdown(void)
{
	for (int i=0;i<8;i++) if (pads[i].handle) SDL_CloseGamepad(pads[i].handle);
	memset(pads,0,sizeof(pads)); Sandbox_InputReset(); captured=false; focused=true;
	memset(playerPads,0,sizeof(playerPads)); memset(keyboardPlayers,0,sizeof(keyboardPlayers)); keyboardPlayers[0]=true;
	autoAssign=true; pointer.relative=pendingPointer.relative=false;
}

bool Sandbox_InputPlayer(int player,bool keyboard,SDL_JoystickID gamepad)
{
	if (player<0 || player>=SANDBOX_INPUT_PLAYERS) return false;
	bool present=!gamepad;
	for (int i=0;i<8;i++) present=present || pads[i].id==gamepad;
	if (!present) return false;
	if (player==0) autoAssign=false;
	if (gamepad) for (int p=0;p<SANDBOX_INPUT_PLAYERS;p++) if (p!=player && playerPads[p]==gamepad) playerPads[p]=0;
	keyboardPlayers[player]=keyboard; playerPads[player]=gamepad; refresh(); return true;
}
int Sandbox_InputDevices(SDL_JoystickID* ids,int capacity)
{
	int result=0;
	for (int i=0;i<8 && result<capacity;i++) if (pads[i].id) ids[result++]=pads[i].id;
	return result;
}
SandboxPointerState Sandbox_InputPointer(int player) { return player>=0 && player<SANDBOX_INPUT_PLAYERS && keyboardPlayers[player] ? pointer : (SandboxPointerState){0}; }
bool Sandbox_InputPointerMode(SDL_Window* window,bool relative)
{
	if (!window || !SDL_SetWindowRelativeMouseMode(window,relative)) return false;
	pointer.relative=pendingPointer.relative=relative; return true;
}
