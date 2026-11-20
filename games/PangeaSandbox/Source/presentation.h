#pragma once
#include "pangea_engine.h"

enum { SANDBOX_IMAGES=64, SANDBOX_FONTS=16, SANDBOX_GLYPHS=512, SANDBOX_KERNING=512, SANDBOX_PRESENTATION_NODES=256 };
typedef struct { unsigned int slot,generation; } SandboxImageHandle;
typedef struct { PEMaterial material; unsigned int generation; } SandboxImage;
typedef struct { unsigned int codepoint; float x,y,width,height,advance,offsetX,offsetY; } SandboxGlyph;
typedef struct { unsigned int left,right; float amount; } SandboxKerning;
typedef struct {
	char id[64]; SandboxImageHandle image; float lineHeight;
	int count,kerningCount; SandboxGlyph glyphs[SANDBOX_GLYPHS]; SandboxKerning kerning[SANDBOX_KERNING];
} SandboxFont;
typedef struct {
	char id[64],text[1024],font[64]; SandboxImageHandle image;
	int type,view,layer,blend,align;
	float x,y,z,width,height,scale,rotation,anchorX,anchorY,pivotX,pivotY,wrapWidth;
	float u,v,uvWidth,uvHeight; PEColor color;
	bool depthTest,depthWrite;
} SandboxPresentationNode;
typedef struct {
	float referenceWidth,referenceHeight; bool stretch;
	int count; SandboxPresentationNode nodes[SANDBOX_PRESENTATION_NODES];
} SandboxPresentation;
typedef struct { float width,height; unsigned int glyphs,lines; } SandboxTextMetrics;
#ifdef __cplusplus
extern "C" {
#endif
extern SandboxImage gSandboxImages[SANDBOX_IMAGES];
extern SandboxFont gSandboxFonts[SANDBOX_FONTS];
extern SandboxPresentation gSandboxPresentation;
struct lua_State;
void Sandbox_PresentationReset(void);
bool Sandbox_ImageLoad(const char* path,const char* alpha,SandboxImageHandle* handle,char* error,size_t capacity);
bool Sandbox_ImageRelease(SandboxImageHandle handle);
const PEMaterial* Sandbox_Image(SandboxImageHandle handle);
bool Sandbox_ImageHandle(const char* source,SandboxImageHandle* handle);
void Sandbox_ImageID(SandboxImageHandle handle,char* output,size_t capacity);
const SandboxFont* Sandbox_Font(const char* id);
const SandboxGlyph* Sandbox_FontGlyph(const SandboxFont* font,unsigned int codepoint);
float Sandbox_FontKerning(const SandboxFont* font,unsigned int left,unsigned int right);
bool Sandbox_UTF8(const char** cursor,unsigned int* codepoint);
bool Sandbox_TextValid(const char* text);
SandboxTextMetrics Sandbox_TextMeasure(const SandboxFont* font,const char* text,float wrapWidth);
void Sandbox_AddPresentationModule(struct lua_State* lua);
void Sandbox_AddPresentationNodes(struct lua_State* lua);
void Sandbox_RenderPresentation(int view,int width,int height);
void Sandbox_RenderPresentationReset(void);
#ifdef __cplusplus
}
#endif
