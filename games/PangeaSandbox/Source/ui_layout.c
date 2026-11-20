#include "sandbox.h"
#include <math.h>
#include <string.h>

static float lines(const char* text)
{
	int count=1,column=0;
	for (const unsigned char* p=(const unsigned char*)text;*p;p++)
	{
		if ((*p&0xc0)==0x80) continue;
		if (*p=='\n' || column==32) { count++; column=0; }
		if (*p!='\n') column++;
	}
	return count;
}
static float row(int index)
{
	const SandboxWidget* widget=&gSession.ui.nodes[index];
	return lines(widget->text)*18+(widget->type==1 ? 22 : widget->type==2 ? 32 : 14);
}

float Sandbox_UITitleHeight(void) { return lines(gSession.ui.title)*18+24; }

SDL_FRect Sandbox_UIPanel(int width,int height)
{
	float total=Sandbox_UITitleHeight()+16;
	for (int i=0;i<gSession.ui.count;i++) total+=row(i);
	float w=fminf(360,fmaxf(1,width-40)),h=fminf(total,fmaxf(1,height-40));
	gSession.ui.scroll=fmaxf(0,fminf(gSession.ui.scroll,total-h));
	return (SDL_FRect){gSession.ui.modal ? (width-w)/2 : 20,gSession.ui.modal ? (height-h)/2 : 20,w,h};
}

SDL_FRect Sandbox_UIBounds(int width,int height,int index)
{
	SDL_FRect panel=Sandbox_UIPanel(width,height);
	float top=panel.y+Sandbox_UITitleHeight()-gSession.ui.scroll;
	for (int i=0;i<index;i++) top+=row(i);
	return (SDL_FRect){panel.x+10,top,panel.w-20,row(index)};
}
