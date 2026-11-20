#include "sandbox.h"
#include "presentation.h"
#include <lua.h>
#include <string.h>
#include <math.h>

static bool number(lua_State* lua,int table,const char* key,float* output)
{
	lua_getfield(lua,table,key); bool absent=lua_isnil(lua,-1); lua_pop(lua,1);
	return absent || Sandbox_Number(lua,table,key,output);
}

static bool boolean(lua_State* lua,int table,const char* key,bool* output)
{
	lua_getfield(lua,table,key);
	bool valid=lua_isnil(lua,-1) || lua_isboolean(lua,-1);
	if (lua_isboolean(lua,-1)) *output=lua_toboolean(lua,-1);
	lua_pop(lua,1); return valid;
}

static bool string(lua_State* lua,int table,const char* key,char* output,size_t capacity,bool optional)
{
	lua_getfield(lua,table,key);
	if (optional && lua_isnil(lua,-1)) { lua_pop(lua,1); return true; }
	size_t length=0; const char* text=lua_type(lua,-1)==LUA_TSTRING ? lua_tolstring(lua,-1,&length) : NULL;
	bool valid=text && length<capacity && strlen(text)==length && Sandbox_TextValid(text);
	if (valid) memcpy(output,text,length+1);
	lua_pop(lua,1); return valid;
}

static bool image_field(lua_State* lua,int table,SandboxImageHandle* output)
{
	char id[48]={0}; return string(lua,table,"image",id,sizeof(id),false) && Sandbox_ImageHandle(id,output);
}

static const char* path(lua_State* lua,int index,char* resolved,size_t capacity)
{
	size_t length=0; const char* source=lua_type(lua,index)==LUA_TSTRING ? lua_tolstring(lua,index,&length) : NULL;
	return source && length>0 && length<1024 && strlen(source)==length && Sandbox_ResolveAsset(source,resolved,capacity) ? resolved : NULL;
}

static int image(lua_State* lua)
{
	char resolved[1024],mask[1024],error[256]={0}; SandboxImageHandle handle={0};
	const char* source=path(lua,1,resolved,sizeof(resolved));
	const char* alpha=lua_isnoneornil(lua,2) ? NULL : path(lua,2,mask,sizeof(mask));
	bool valid=Sandbox_MutationAllowed(lua) && source && (lua_isnoneornil(lua,2) || alpha);
	bool ok=valid && Sandbox_ImageLoad(source,alpha,&handle,error,sizeof(error));
	Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Image requires a permitted path and callback");
	if (ok)
	{
		char id[48]; Sandbox_ImageID(handle,id,sizeof(id)); const PEMaterial* material=Sandbox_Image(handle);
		lua_pushstring(lua,id); lua_setfield(lua,-2,"id");
		lua_pushinteger(lua,material->width); lua_setfield(lua,-2,"width");
		lua_pushinteger(lua,material->height); lua_setfield(lua,-2,"height");
	}
	return 1;
}

static int release_image(lua_State* lua)
{
	SandboxImageHandle handle={0}; const char* id=lua_type(lua,1)==LUA_TSTRING ? lua_tostring(lua,1) : NULL;
	bool ok=Sandbox_MutationAllowed(lua) && Sandbox_ImageHandle(id,&handle) && Sandbox_ImageRelease(handle);
	return Sandbox_Result(lua,ok,ok ? "" : "Image is stale or referenced by a font/presentation");
}

static bool point(lua_State* lua,int table,const char* field,unsigned int* output)
{
	lua_getfield(lua,table,field); lua_Integer value=lua_isinteger(lua,-1) ? lua_tointeger(lua,-1) : -1;
	bool valid=value>=0 && value<=0x10ffff && !(value>=0xd800 && value<=0xdfff);
	if (valid) *output=(unsigned int)value;
	lua_pop(lua,1); return valid;
}

static bool glyph(lua_State* lua,int table,SandboxGlyph* g,const PEMaterial* image)
{
	return lua_istable(lua,table) && point(lua,table,"codepoint",&g->codepoint) &&
		Sandbox_Number(lua,table,"x",&g->x) && Sandbox_Number(lua,table,"y",&g->y) &&
		Sandbox_Number(lua,table,"width",&g->width) && Sandbox_Number(lua,table,"height",&g->height) &&
		Sandbox_Number(lua,table,"advance",&g->advance) && number(lua,table,"offsetX",&g->offsetX) && number(lua,table,"offsetY",&g->offsetY) &&
		g->x>=0 && g->y>=0 && g->width>=0 && g->height>=0 && g->advance>=0 &&
		g->x+g->width<=image->width && g->y+g->height<=image->height;
}

static int font(lua_State* lua)
{
	SandboxFont* next=lua_newuserdatauv(lua,sizeof(*next),0); memset(next,0,sizeof(*next));
	bool valid=Sandbox_MutationAllowed(lua) && lua_istable(lua,1) && string(lua,1,"id",next->id,sizeof(next->id),false) && next->id[0] &&
		image_field(lua,1,&next->image) && Sandbox_Number(lua,1,"lineHeight",&next->lineHeight) && next->lineHeight>0;
	const PEMaterial* image=Sandbox_Image(next->image);
	if (!valid) return Sandbox_Result(lua,false,"Font requires an ID, live atlas, positive lineHeight and glyph metrics");
	lua_getfield(lua,1,"glyphs"); valid=lua_istable(lua,-1) && lua_rawlen(lua,-1)>0 && lua_rawlen(lua,-1)<=SANDBOX_GLYPHS;
	if (valid) next->count=(int)lua_rawlen(lua,-1);
	for (int i=0;valid && i<next->count;i++)
	{
		lua_rawgeti(lua,-1,i+1); valid=glyph(lua,lua_absindex(lua,-1),&next->glyphs[i],image); lua_pop(lua,1);
		for (int j=0;valid && j<i;j++) if (next->glyphs[j].codepoint==next->glyphs[i].codepoint) valid=false;
	}
	lua_pop(lua,1); lua_getfield(lua,1,"kerning");
	valid=valid && (lua_isnil(lua,-1) || (lua_istable(lua,-1) && lua_rawlen(lua,-1)<=SANDBOX_KERNING));
	if (valid && lua_istable(lua,-1)) next->kerningCount=(int)lua_rawlen(lua,-1);
	for (int i=0;valid && i<next->kerningCount;i++)
	{
		lua_rawgeti(lua,-1,i+1); int table=lua_absindex(lua,-1); SandboxKerning* k=&next->kerning[i];
		valid=lua_istable(lua,table) && point(lua,table,"left",&k->left) && point(lua,table,"right",&k->right) && Sandbox_Number(lua,table,"amount",&k->amount);
		lua_pop(lua,1);
		for (int j=0;valid && j<i;j++) if (next->kerning[j].left==k->left && next->kerning[j].right==k->right) valid=false;
	}
	lua_pop(lua,1); int slot=-1;
	for (int i=0;i<SANDBOX_FONTS;i++) if (!strcmp(next->id,gSandboxFonts[i].id)) { slot=i; break; }
	if (slot<0) for (int i=0;i<SANDBOX_FONTS;i++) if (!gSandboxFonts[i].id[0]) { slot=i; break; }
	valid=valid && slot>=0;
	if (valid) gSandboxFonts[slot]=*next;
	return Sandbox_Result(lua,valid,valid ? "" : "Invalid/duplicate glyphs, atlas bounds, kerning, or font budget");
}

static int release_font(lua_State* lua)
{
	const char* id=lua_type(lua,1)==LUA_TSTRING ? lua_tostring(lua,1) : NULL;
	const SandboxFont* font=id ? Sandbox_Font(id) : NULL;
	bool ok=Sandbox_MutationAllowed(lua) && font;
	for (int i=0;ok && i<gSandboxPresentation.count;i++) if (!strcmp(gSandboxPresentation.nodes[i].font,id)) ok=false;
	if (ok) for (int i=0;i<SANDBOX_FONTS;i++) if (&gSandboxFonts[i]==font) gSandboxFonts[i]=(SandboxFont){0};
	return Sandbox_Result(lua,ok,ok ? "" : "Font is missing or referenced by presentation");
}

static int measure(lua_State* lua)
{
	const char* id=lua_type(lua,1)==LUA_TSTRING ? lua_tostring(lua,1) : NULL;
	size_t length=0; const char* text=lua_type(lua,2)==LUA_TSTRING ? lua_tolstring(lua,2,&length) : NULL;
	const SandboxFont* font=id ? Sandbox_Font(id) : NULL;
	float wrap=lua_isnumber(lua,3) ? (float)lua_tonumber(lua,3) : 0;
	if (!font || !text || length>=1024 || strlen(text)!=length || !Sandbox_TextValid(text) || !isfinite(wrap) || wrap<0 || wrap>1e7f || (!lua_isnoneornil(lua,3) && !lua_isnumber(lua,3)))
	{ lua_pushnil(lua); return 1; }
	SandboxTextMetrics metrics=Sandbox_TextMeasure(font,text,wrap);
	lua_createtable(lua,0,4);
	lua_pushnumber(lua,metrics.width); lua_setfield(lua,-2,"width");
	lua_pushnumber(lua,metrics.height); lua_setfield(lua,-2,"height");
	lua_pushinteger(lua,metrics.glyphs); lua_setfield(lua,-2,"glyphs");
	lua_pushinteger(lua,metrics.lines); lua_setfield(lua,-2,"lines"); return 1;
}

void Sandbox_AddPresentationModule(lua_State* lua)
{
	lua_pushcfunction(lua,image); lua_setfield(lua,-2,"image");
	lua_pushcfunction(lua,release_image); lua_setfield(lua,-2,"releaseImage");
	lua_pushcfunction(lua,font); lua_setfield(lua,-2,"font");
	lua_pushcfunction(lua,release_font); lua_setfield(lua,-2,"releaseFont");
	lua_pushcfunction(lua,measure); lua_setfield(lua,-2,"measureText");
	Sandbox_AddPresentationNodes(lua);
}
