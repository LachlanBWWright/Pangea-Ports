#pragma once
#include <SDL3/SDL.h>
#include <stdbool.h>

enum { SANDBOX_INPUT_BINDINGS=64, SANDBOX_INPUT_SOURCES=8, SANDBOX_INPUT_PLAYERS=4 };
typedef struct
{
	SDL_Scancode keys[SANDBOX_INPUT_SOURCES],negativeKeys[SANDBOX_INPUT_SOURCES];
	SDL_GamepadButton buttons[SANDBOX_INPUT_SOURCES];
	int keyCount,negativeKeyCount,buttonCount;
	SDL_GamepadAxis axis;
	float deadzone,scale;
} SandboxInputBinding;
typedef struct { float value; bool held,pressed,released; } SandboxInputState;
typedef struct { float x,y,dx,dy,wheelX,wheelY; unsigned buttons,pressed,released; bool relative; } SandboxPointerState;
bool Sandbox_InputBindPlayer(int player,const char* name,const SandboxInputBinding* binding);
SandboxInputState Sandbox_InputReadPlayer(int player,const char* name);
bool Sandbox_InputPlayer(int player,bool keyboard,SDL_JoystickID gamepad);
int Sandbox_InputDevices(SDL_JoystickID* ids,int capacity);
SandboxPointerState Sandbox_InputPointer(int player);
bool Sandbox_InputPointerMode(SDL_Window* window,bool relative);
bool Sandbox_InputBind(const char* name,const SandboxInputBinding* binding);
SandboxInputState Sandbox_InputRead(const char* name);
void Sandbox_InputEvent(const SDL_Event* event);
void Sandbox_InputInit(void);
void Sandbox_InputCapture(bool captured);
void Sandbox_InputStep(void);
void Sandbox_InputReset(void);
void Sandbox_InputShutdown(void);
struct lua_State;
void Sandbox_AddInputModule(struct lua_State* lua);
