#include "presentation.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <math.h>

SandboxImage gSandboxImages[SANDBOX_IMAGES];
SandboxFont gSandboxFonts[SANDBOX_FONTS];
SandboxPresentation gSandboxPresentation={.referenceWidth=640,.referenceHeight=480};
static unsigned int nextGeneration=1;
enum { IMAGE_BYTES=64*1024*1024 };

void Sandbox_PresentationReset(void)
{
	for (int i=0;i<SANDBOX_IMAGES;i++) free(gSandboxImages[i].material.rgba);
	memset(gSandboxImages,0,sizeof(gSandboxImages));
	memset(gSandboxFonts,0,sizeof(gSandboxFonts));
	gSandboxPresentation=(SandboxPresentation){.referenceWidth=640,.referenceHeight=480};
}

const PEMaterial* Sandbox_Image(SandboxImageHandle handle)
{
	if (!handle.generation || handle.slot>=SANDBOX_IMAGES) return NULL;
	const SandboxImage* image=&gSandboxImages[handle.slot];
	return image->generation==handle.generation && image->material.rgba ? &image->material : NULL;
}

bool Sandbox_ImageLoad(const char* path,const char* alpha,SandboxImageHandle* handle,char* error,size_t capacity)
{
	unsigned int slot=0;
	while (slot<SANDBOX_IMAGES && gSandboxImages[slot].material.rgba) slot++;
	if (slot==SANDBOX_IMAGES) { snprintf(error,capacity,"Image capacity exhausted"); return false; }
	PEMaterial material={.color={1,1,1,1}};
	PEModel temporary={.materials=&material,.materialCount=1};
	if (!PEModel_LoadTexture(&temporary,0,path,error,capacity)) return false;
	if (alpha && alpha[0])
	{
		PEMaterial mask={0}; PEModel maskModel={.materials=&mask,.materialCount=1};
		bool valid=PEModel_LoadTexture(&maskModel,0,alpha,error,capacity) && mask.width==material.width && mask.height==material.height;
		if (valid) for (size_t i=0;i<(size_t)material.width*material.height;i++) material.rgba[i*4+3]=mask.rgba[i*4];
		free(mask.rgba);
		if (!valid) { free(material.rgba); snprintf(error,capacity,"Alpha image must decode and match the color image dimensions"); return false; }
	}
	size_t bytes=(size_t)material.width*material.height*4;
	for (int i=0;i<SANDBOX_IMAGES;i++) bytes+=(size_t)gSandboxImages[i].material.width*gSandboxImages[i].material.height*4;
	if (bytes>IMAGE_BYTES) { free(material.rgba); snprintf(error,capacity,"Presentation images exceed 64 MiB"); return false; }
	unsigned int generation=nextGeneration++;
	if (!nextGeneration) nextGeneration=1;
	gSandboxImages[slot]=(SandboxImage){material,generation};
	*handle=(SandboxImageHandle){slot,generation}; return true;
}

static bool same(SandboxImageHandle a,SandboxImageHandle b) { return a.slot==b.slot && a.generation==b.generation; }

bool Sandbox_ImageRelease(SandboxImageHandle handle)
{
	if (!Sandbox_Image(handle)) return false;
	for (int i=0;i<SANDBOX_FONTS;i++) if (gSandboxFonts[i].id[0] && same(gSandboxFonts[i].image,handle)) return false;
	for (int i=0;i<gSandboxPresentation.count;i++) if (same(gSandboxPresentation.nodes[i].image,handle)) return false;
	free(gSandboxImages[handle.slot].material.rgba); gSandboxImages[handle.slot]=(SandboxImage){0}; return true;
}

void Sandbox_ImageID(SandboxImageHandle handle,char* output,size_t capacity)
{
	snprintf(output,capacity,"image:%u@%u",handle.slot,handle.generation);
}

bool Sandbox_ImageHandle(const char* source,SandboxImageHandle* handle)
{
	if (!source || strncmp(source,"image:",6)) return false;
	const char* cursor=source+6; char* end=NULL;
	if (*cursor<'0' || *cursor>'9') return false;
	errno=0; unsigned long slot=strtoul(cursor,&end,10);
	if (errno || slot>=SANDBOX_IMAGES || *end!='@') return false;
	cursor=end+1; if (*cursor<'0' || *cursor>'9') return false;
	errno=0; unsigned long generation=strtoul(cursor,&end,10);
	if (errno || !generation || generation>UINT32_MAX || *end) return false;
	SandboxImageHandle candidate={(unsigned int)slot,(unsigned int)generation};
	if (!Sandbox_Image(candidate)) return false;
	*handle=candidate; return true;
}

const SandboxFont* Sandbox_Font(const char* id)
{
	for (int i=0;i<SANDBOX_FONTS;i++) if (gSandboxFonts[i].id[0] && !strcmp(id,gSandboxFonts[i].id)) return &gSandboxFonts[i];
	return NULL;
}

const SandboxGlyph* Sandbox_FontGlyph(const SandboxFont* font,unsigned int codepoint)
{
	if (!font) return NULL;
	const SandboxGlyph* fallback=NULL;
	for (int i=0;i<font->count;i++)
	{
		if (font->glyphs[i].codepoint==codepoint) return &font->glyphs[i];
		if (font->glyphs[i].codepoint==0xfffd) fallback=&font->glyphs[i];
	}
	return fallback;
}

float Sandbox_FontKerning(const SandboxFont* font,unsigned int left,unsigned int right)
{
	for (int i=0;i<font->kerningCount;i++) if (font->kerning[i].left==left && font->kerning[i].right==right) return font->kerning[i].amount;
	return 0;
}

bool Sandbox_UTF8(const char** cursor,unsigned int* codepoint)
{
	const unsigned char* p=(const unsigned char*)*cursor;
	unsigned int value=*p++,count=0,minimum=0;
	if (value<0x80) { *codepoint=value; *cursor=(const char*)p; return value!=0; }
	if (value>=0xc2 && value<=0xdf) { value&=31; count=1; minimum=0x80; }
	else if (value>=0xe0 && value<=0xef) { value&=15; count=2; minimum=0x800; }
	else if (value>=0xf0 && value<=0xf4) { value&=7; count=3; minimum=0x10000; }
	else return false;
	for (unsigned int i=0;i<count;i++) { if ((*p&0xc0)!=0x80) return false; value=(value<<6)|(*p++&63); }
	if (value<minimum || value>0x10ffff || (value>=0xd800 && value<=0xdfff)) return false;
	*codepoint=value; *cursor=(const char*)p; return true;
}

bool Sandbox_TextValid(const char* text)
{
	while (*text) { unsigned int point; if (!Sandbox_UTF8(&text,&point)) return false; }
	return true;
}

SandboxTextMetrics Sandbox_TextMeasure(const SandboxFont* font,const char* text,float wrapWidth)
{
	SandboxTextMetrics result={0};
	if (!font || !text || !Sandbox_TextValid(text)) return result;
	float x=0; unsigned int previous=0; result.lines=1;
	while (*text)
	{
		unsigned int point; if (!Sandbox_UTF8(&text,&point)) break;
		const SandboxGlyph* glyph=Sandbox_FontGlyph(font,point);
		float advance=glyph ? glyph->advance+Sandbox_FontKerning(font,previous,point) : font->lineHeight*.5f;
		if (point=='\n' || (wrapWidth>0 && x>0 && x+advance>wrapWidth))
		{ result.width=fmaxf(result.width,x); x=0; previous=0; result.lines++; if (point=='\n') continue; advance=glyph ? glyph->advance : font->lineHeight*.5f; }
		x+=advance; previous=point; result.glyphs++;
	}
	result.width=fmaxf(result.width,x); result.height=result.lines*font->lineHeight; return result;
}
