#include "sandbox.h"
#include "pangea_inspector_json.h"
#include <string.h>

static SDL_Gamepad* gamepad;

void Sandbox_UIShutdown(void)
{
	if (gamepad) SDL_CloseGamepad(gamepad);
	gamepad=NULL;
}

void Sandbox_UIReset(void)
{
	memset(&gSession.ui,0,sizeof(gSession.ui)); gSession.ui.focus=-1; gSession.actionCount=0;
}

bool Sandbox_UIAction(const char* id,uint32_t generation,uint32_t revision)
{
	if (!id || generation!=gSession.generation || revision!=gSession.ui.revision || gSession.actionCount>=SANDBOX_UI_EVENTS) return false;
	for (int i=0;i<gSession.ui.count;i++)
	{
		const SandboxWidget* node=&gSession.ui.nodes[i];
		if (node->type!=1 || node->disabled || strcmp(node->id,id)) continue;
		SandboxUIAction* action=&gSession.actions[gSession.actionCount++];
		memcpy(action->id,node->id,sizeof(action->id)); action->generation=generation; action->revision=revision; return true;
	}
	return false;
}

static void focus(int direction)
{
	for (int i=1;i<=gSession.ui.count;i++)
	{
		int index=(gSession.ui.focus+direction*i+gSession.ui.count*2)%gSession.ui.count;
		if (gSession.ui.nodes[index].type!=1 || gSession.ui.nodes[index].disabled) continue;
		gSession.ui.focus=index; gSession.ui.keyboardFocus=true;
		if (gWorld.window)
		{
			int width,height; SDL_GetWindowSize(gWorld.window,&width,&height);
			SDL_FRect panel=Sandbox_UIPanel(width,height),bounds=Sandbox_UIBounds(width,height,index);
			if (bounds.y<panel.y+Sandbox_UITitleHeight()) gSession.ui.scroll-=panel.y+Sandbox_UITitleHeight()-bounds.y;
			if (bounds.y+bounds.h>panel.y+panel.h-10) gSession.ui.scroll+=bounds.y+bounds.h-panel.y-panel.h+10;
		}
		return;
	}
}

static bool activate(void)
{
	int index=gSession.ui.focus;
	return index>=0 && index<gSession.ui.count && Sandbox_UIAction(gSession.ui.nodes[index].id,gSession.generation,gSession.ui.revision);
}

bool Sandbox_UIInput(const SDL_Event* event)
{
	// Releases must reach gameplay even when a modal consumes keyboard input.
	if (event->type==SDL_EVENT_KEY_UP && event->key.scancode>=0 && event->key.scancode<SDL_SCANCODE_COUNT)
		gWorld.keys[event->key.scancode]=false;
	if (event->type==SDL_EVENT_GAMEPAD_ADDED && !gamepad) gamepad=SDL_OpenGamepad(event->gdevice.which);
	if (event->type==SDL_EVENT_GAMEPAD_REMOVED && gamepad && SDL_GetGamepadID(gamepad)==event->gdevice.which) Sandbox_UIShutdown();
#ifdef __EMSCRIPTEN__
	(void)event; return gSession.ui.modal;
#else
	if (!gSession.ui.count) return false;
	if (event->type==SDL_EVENT_KEY_DOWN)
	{
		SDL_Scancode key=event->key.scancode;
		if (key==SDL_SCANCODE_TAB || ((gSession.ui.modal || gSession.ui.keyboardFocus) && (key==SDL_SCANCODE_DOWN || key==SDL_SCANCODE_UP)))
		{ focus(key==SDL_SCANCODE_UP || (event->key.mod&SDL_KMOD_SHIFT) ? -1 : 1); return true; }
		if ((gSession.ui.modal || gSession.ui.keyboardFocus) && (key==SDL_SCANCODE_RETURN || key==SDL_SCANCODE_SPACE)) return activate() || gSession.ui.modal;
		for (int i=0;i<gSession.ui.count;i++) if (gSession.ui.nodes[i].shortcut[0] && SDL_GetScancodeFromName(gSession.ui.nodes[i].shortcut)==key)
			return Sandbox_UIAction(gSession.ui.nodes[i].id,gSession.generation,gSession.ui.revision);
	}
	if (event->type==SDL_EVENT_GAMEPAD_BUTTON_DOWN)
	{
		if (event->gbutton.button==SDL_GAMEPAD_BUTTON_DPAD_DOWN) { focus(1); return true; }
		if (event->gbutton.button==SDL_GAMEPAD_BUTTON_DPAD_UP) { focus(-1); return true; }
		if (event->gbutton.button==SDL_GAMEPAD_BUTTON_SOUTH && (gSession.ui.modal || gSession.ui.keyboardFocus)) return activate();
	}
	if (event->type==SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.button==SDL_BUTTON_LEFT)
	{
		int width,height; SDL_GetWindowSize(gWorld.window,&width,&height);
		SDL_FRect panel=Sandbox_UIPanel(width,height);
		bool inside=event->button.x>=panel.x && event->button.x<=panel.x+panel.w && event->button.y>=panel.y+Sandbox_UITitleHeight() && event->button.y<=panel.y+panel.h;
		for (int i=0;inside && i<gSession.ui.count;i++)
		{
			SDL_FRect bounds=Sandbox_UIBounds(width,height,i);
			if (event->button.y<bounds.y || event->button.y>=bounds.y+bounds.h || gSession.ui.nodes[i].type!=1) continue;
			gSession.ui.focus=i; gSession.ui.keyboardFocus=true; return activate();
		}
		if (!inside) gSession.ui.keyboardFocus=false;
	}
	if (event->type==SDL_EVENT_MOUSE_WHEEL)
	{
		int width,height; SDL_GetWindowSize(gWorld.window,&width,&height);
		float x,y; SDL_GetMouseState(&x,&y); SDL_FRect panel=Sandbox_UIPanel(width,height);
		if (gSession.ui.modal || (x>=panel.x && x<=panel.x+panel.w && y>=panel.y && y<=panel.y+panel.h))
		{ gSession.ui.scroll-=event->wheel.y*36; return true; }
	}
	return gSession.ui.modal && (event->type==SDL_EVENT_KEY_DOWN || event->type==SDL_EVENT_KEY_UP || event->type==SDL_EVENT_MOUSE_BUTTON_DOWN);
#endif
}

const char* Sandbox_UIJSON(void)
{
	static char bytes[160*1024]; PangeaInspectorJSON json={bytes,sizeof(bytes),0,false};
	InspectorJSON_Append(&json,"{\"version\":1,\"generation\":%u,\"revision\":%u,\"modal\":%s,\"title\":",gSession.generation,gSession.ui.revision,gSession.ui.modal ? "true" : "false");
	InspectorJSON_String(&json,gSession.ui.title); InspectorJSON_Append(&json,",\"widgets\":[");
	for (int i=0;i<gSession.ui.count;i++)
	{
		const SandboxWidget* node=&gSession.ui.nodes[i];
		InspectorJSON_Append(&json,"%s{\"id\":",i ? "," : ""); InspectorJSON_String(&json,node->id);
		InspectorJSON_Append(&json,",\"type\":\"%s\",\"text\":",node->type==1 ? "button" : node->type==2 ? "meter" : "text"); InspectorJSON_String(&json,node->text);
		InspectorJSON_Append(&json,",\"shortcut\":"); InspectorJSON_String(&json,node->shortcut);
		InspectorJSON_Append(&json,",\"disabled\":%s,\"value\":%.9g,\"max\":%.9g}",node->disabled ? "true" : "false",node->value,node->max);
	}
	InspectorJSON_Append(&json,"]}");
	return json.overflow ? "{}" : bytes;
}
