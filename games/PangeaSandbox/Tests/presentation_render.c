#include "sandbox.h"
#include "presentation.h"
#include "camera.h"
#include "game.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fixture(const char* path)
{
	unsigned char bytes[34]={0}; bytes[2]=2; bytes[12]=2; bytes[14]=2; bytes[16]=32; bytes[17]=0x28;
	for (int i=0;i<4;i++) { bytes[18+i*4]=0; bytes[19+i*4]=255; bytes[20+i*4]=0; bytes[21+i*4]=255; }
	FILE* file=fopen(path,"wb"); assert(file); assert(fwrite(bytes,1,sizeof(bytes),file)==sizeof(bytes)); assert(fclose(file)==0);
}

static void pixel(int x,int y,int red,int green,int blue)
{
	unsigned char rgba[4]={0}; glReadPixels(x,127-y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
	assert(abs((int)rgba[0]-red)<8 && abs((int)rgba[1]-green)<8 && abs((int)rgba[2]-blue)<8);
}

int main(int argc,char** argv)
{
	assert(argc==2);
	if (!SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr,"SDL video unavailable: %s\n",SDL_GetError()); return 77; }
	char error[512]={0};
	if (!Sandbox_RenderInit(error,sizeof(error))) { fprintf(stderr,"GL renderer unavailable: %s\n",error); SDL_Quit(); return 77; }
	fixture(argv[1]); SandboxImageHandle image; assert(Sandbox_ImageLoad(argv[1],NULL,&image,error,sizeof(error)));
	gSandboxFonts[0]=(SandboxFont){.id="fixture",.image=image,.lineHeight=2,.count=1,.glyphs={{.codepoint='A',.width=1,.height=2,.advance=1}}};
	gSandboxPresentation=(SandboxPresentation){.referenceWidth=128,.referenceHeight=128,.count=5};
	gSandboxPresentation.nodes[0]=(SandboxPresentationNode){.type=2,.x=8,.y=8,.width=32,.height=24,.scale=1,.color={1,0,0,1}};
	gSandboxPresentation.nodes[1]=(SandboxPresentationNode){.type=0,.image=image,.x=48,.y=8,.width=32,.height=24,.scale=1,.uvWidth=1,.uvHeight=1,.color={1,1,1,1}};
	gSandboxPresentation.nodes[2]=(SandboxPresentationNode){.type=1,.font="fixture",.text="A",.x=8,.y=48,.width=16,.height=16,.scale=8,.color={1,1,1,1}};
	gSandboxPresentation.nodes[3]=(SandboxPresentationNode){.type=3,.image=image,.width=.8f,.height=.2f,.scale=1,.pivotX=.5f,.pivotY=.5f,.uvWidth=1,.uvHeight=1,.color={1,1,1,1}};
	gSandboxPresentation.nodes[4]=(SandboxPresentationNode){.type=2,.view=2,.x=48,.y=96,.width=32,.height=24,.scale=1,.color={1,0,0,1}};
	gSandboxViews[0]=(SandboxView){.camera={0,0,10},.target={0,0,0},.up={1,0,0},.fov=60,.enabled=true};
	glViewport(0,0,128,128); glDisable(GL_SCISSOR_TEST); glClearColor(0,0,1,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
	glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(-1,1,-1,1,-1,1);
	glMatrixMode(GL_MODELVIEW); glLoadIdentity(); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
	Sandbox_RenderPresentation(0,128,128); glFinish();
	pixel(16,16,255,0,0); pixel(56,16,0,255,0); pixel(12,56,0,255,0);
	pixel(64,84,0,255,0); pixel(84,64,0,0,255); pixel(64,108,0,0,255);
	GLboolean write=GL_FALSE; glGetBooleanv(GL_DEPTH_WRITEMASK,&write);
	assert(glIsEnabled(GL_DEPTH_TEST) && write && glGetError()==GL_NO_ERROR);
	Sandbox_Clear(); Sandbox_RenderShutdown(); SDL_Quit(); remove(argv[1]);
	puts("Native framebuffer verified textured sprites, font glyphs, rolled billboards, HUD colors, viewport filtering and GL state");
}
