#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <SDL3/SDL.h>

enum { SANDBOX_UI_NODES=64, SANDBOX_UI_EVENTS=32 };
struct lua_State;
typedef struct
{
	char id[64],text[256],shortcut[32];
	int type;
	bool disabled;
	float value,max;
} SandboxWidget;
typedef struct
{
	char title[128];
	bool modal;
	bool keyboardFocus;
	float scroll;
	int count,focus;
	uint32_t revision;
	SandboxWidget nodes[SANDBOX_UI_NODES];
} SandboxUI;
typedef struct { char id[64]; uint32_t generation,revision; } SandboxUIAction;

#ifdef __cplusplus
extern "C" {
#endif
void Sandbox_UIReset(void);
bool Sandbox_UIAction(const char* id,uint32_t generation,uint32_t revision);
bool Sandbox_UIInput(const SDL_Event* event);
const char* Sandbox_UIJSON(void);
void Sandbox_AddUIModule(struct lua_State* lua);
void Sandbox_RenderUI(int width,int height);
void Sandbox_UIShutdown(void);
SDL_FRect Sandbox_UIPanel(int width,int height);
SDL_FRect Sandbox_UIBounds(int width,int height,int index);
float Sandbox_UITitleHeight(void);
#ifdef __cplusplus
}
#endif
