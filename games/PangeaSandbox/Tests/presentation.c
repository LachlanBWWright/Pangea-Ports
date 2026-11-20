#include "presentation.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void unicode(void)
{
	const char* text="A\xc3\xa9\xf0\x9f\xa6\x95"; unsigned int point;
	assert(Sandbox_UTF8(&text,&point) && point=='A');
	assert(Sandbox_UTF8(&text,&point) && point==0xe9);
	assert(Sandbox_UTF8(&text,&point) && point==0x1f995);
	assert(!*text);
	assert(!Sandbox_TextValid("\xc0\xaf"));
	assert(!Sandbox_TextValid("\xed\xa0\x80"));
	assert(!Sandbox_TextValid("\xf4\x90\x80\x80"));
	assert(!Sandbox_TextValid("\xe2"));
	assert(!Sandbox_TextValid("\x80"));
}

static void metrics(void)
{
	SandboxFont font={.lineHeight=16,.count=3,.kerningCount=1,
		.glyphs={{.codepoint='A',.advance=10},{.codepoint=0xe9,.advance=8},{.codepoint=0xfffd,.advance=6}},
		.kerning={{'A',0xe9,-2}}};
	SandboxTextMetrics measured=Sandbox_TextMeasure(&font,"A\xc3\xa9",0);
	assert(measured.width==16 && measured.height==16 && measured.glyphs==2 && measured.lines==1);
	measured=Sandbox_TextMeasure(&font,"A\xc3\xa9\nA",0);
	assert(measured.width==16 && measured.height==32 && measured.glyphs==3 && measured.lines==2);
	measured=Sandbox_TextMeasure(&font,"A\xc3\xa9",15);
	assert(measured.width==10 && measured.height==32 && measured.lines==2);
	measured=Sandbox_TextMeasure(&font,"\xf0\x9f\xa6\x95",0);
	assert(measured.width==6 && measured.glyphs==1);
}

static void fixture(const char* path)
{
	unsigned char tga[34]={0}; tga[2]=2; tga[12]=2; tga[14]=2; tga[16]=32; tga[17]=0x28;
	for (int i=0;i<4;i++) { tga[18+i*4]=10; tga[19+i*4]=20; tga[20+i*4]=30; tga[21+i*4]=255; }
	FILE* file=fopen(path,"wb"); assert(file); assert(fwrite(tga,1,sizeof(tga),file)==sizeof(tga)); assert(fclose(file)==0);
}

static void image(const char* path)
{
	fixture(path); char error[256]={0},id[48]; SandboxImageHandle handle={0},parsed={0};
	assert(Sandbox_ImageLoad(path,NULL,&handle,error,sizeof(error)));
	const PEMaterial* image=Sandbox_Image(handle); assert(image && image->width==2 && image->height==2 && image->rgba[0]==30);
	Sandbox_ImageID(handle,id,sizeof(id)); assert(Sandbox_ImageHandle(id,&parsed));
	assert(!Sandbox_ImageHandle("image:0@9999999999999999999999999999",&parsed));
	assert(!Sandbox_ImageHandle("image:0@1junk",&parsed));
	gSandboxPresentation.count=1; gSandboxPresentation.nodes[0].image=handle;
	assert(!Sandbox_ImageRelease(handle)); gSandboxPresentation.count=0;
	assert(Sandbox_ImageRelease(handle)); assert(!Sandbox_Image(handle)); assert(!Sandbox_ImageHandle(id,&parsed));
	SandboxImageHandle next; assert(Sandbox_ImageLoad(path,path,&next,error,sizeof(error))); assert(next.generation!=handle.generation);
	assert(Sandbox_Image(next)->rgba[3]==30);
	Sandbox_PresentationReset(); assert(!Sandbox_Image(next)); assert(!gSandboxPresentation.count); remove(path);
}

int main(int argc,char** argv)
{
	assert(argc==2); unicode(); metrics(); image(argv[1]);
	puts("Presentation UTF-8, layout, image decode, alpha masks, references and generations passed"); return 0;
}
