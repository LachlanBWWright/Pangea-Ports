#include "sandbox.h"
#ifndef __EMSCRIPTEN__
#include "game.h"
#include "stb_easy_font.h"
#include <string.h>

static void rectangle(float x,float y,float w,float h,PEColor color)
{
	glColor4f(color.r,color.g,color.b,color.a);
	glBegin(GL_TRIANGLES);
	glVertex2f(x,y); glVertex2f(x+w,y); glVertex2f(x+w,y+h);
	glVertex2f(x,y); glVertex2f(x+w,y+h); glVertex2f(x,y+h);
	glEnd();
}

static void text(float x,float y,const char* source,PEColor color)
{
	char label[520]; size_t used=0; int column=0;
	for (const unsigned char* p=(const unsigned char*)source;*p && used<sizeof(label)-2;p++)
	{
		if ((*p&0xc0)==0x80) continue;
		if (*p=='\n' || column==32) { label[used++]='\n'; column=0; if (*p=='\n') continue; }
		label[used++]=*p>=32 && *p<127 ? *p : '?'; column++;
	}
	label[used]='\0';
	_Alignas(float) char buffer[80000]; int quads=stb_easy_font_print(0,0,label,NULL,buffer,sizeof(buffer));
	const unsigned char* bytes=(const unsigned char*)buffer;
	glColor4f(color.r,color.g,color.b,color.a);
	glBegin(GL_TRIANGLES);
	static const int order[]={0,1,2,0,2,3};
	for (int i=0;i<quads;i++) for (int j=0;j<6;j++)
	{
		float point[2]; memcpy(point,bytes+(i*4+order[j])*16,sizeof(point));
		glVertex2f(x+point[0]*1.25f,y+point[1]*1.25f);
	}
	glEnd();
}

void Sandbox_RenderUI(int width,int height)
{
	const SandboxUI* ui=&gSession.ui;
	if (!ui->count && !ui->title[0]) return;
	glPushAttrib(GL_ENABLE_BIT|GL_COLOR_BUFFER_BIT|GL_CURRENT_BIT|GL_TRANSFORM_BIT|GL_SCISSOR_BIT);
	glDisable(GL_DEPTH_TEST); glDisable(GL_LIGHTING); glDisable(GL_TEXTURE_2D); glEnable(GL_BLEND);
	glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity(); glOrtho(0,width,height,0,-1,1);
	glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
	SDL_FRect panel=Sandbox_UIPanel(width,height);
	if (ui->modal) rectangle(0,0,width,height,(PEColor){.01f,.02f,.03f,.65f});
	rectangle(panel.x,panel.y,panel.w,panel.h,(PEColor){.05f,.08f,.1f,.96f});
	text(panel.x+16,panel.y+16,ui->title,(PEColor){.93f,.95f,.9f,1});
	glEnable(GL_SCISSOR_TEST);
	float titleHeight=Sandbox_UITitleHeight();
	glScissor(panel.x,height-panel.y-panel.h,panel.w,fmaxf(0,panel.h-titleHeight));
	for (int i=0;i<ui->count;i++)
	{
		const SandboxWidget* node=&ui->nodes[i]; SDL_FRect bounds=Sandbox_UIBounds(width,height,i); float y=bounds.y;
		PEColor foreground=node->disabled ? (PEColor){.4f,.45f,.45f,1} : (PEColor){.87f,.9f,.85f,1};
		if (node->type==1) rectangle(bounds.x,y-5,bounds.w,bounds.h-6,i==ui->focus ? (PEColor){.36f,.29f,.12f,1} : (PEColor){.13f,.19f,.21f,1});
		if (node->type==2)
		{
			rectangle(bounds.x+6,y+bounds.h-26,bounds.w-12,6,(PEColor){.18f,.22f,.24f,1});
			rectangle(bounds.x+6,y+bounds.h-26,(bounds.w-12)*node->value/node->max,6,(PEColor){.87f,.64f,.24f,1});
		}
		text(bounds.x+6,y,node->text,foreground);
	}
	glPopMatrix(); glMatrixMode(GL_PROJECTION); glPopMatrix(); glPopAttrib();
}
#else
void Sandbox_RenderUI(int width,int height) { (void)width; (void)height; }
#endif
