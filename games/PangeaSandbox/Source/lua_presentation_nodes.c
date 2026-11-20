#include "sandbox.h"
#include "presentation.h"
#include <lua.h>
#include <string.h>

static bool string(lua_State* lua,int table,const char* key,char* output,size_t capacity,bool optional)
{
	lua_getfield(lua,table,key);
	if (optional && lua_isnil(lua,-1)) { lua_pop(lua,1); return true; }
	size_t length=0; const char* text=lua_type(lua,-1)==LUA_TSTRING ? lua_tolstring(lua,-1,&length) : NULL;
	bool ok=text && length<capacity && strlen(text)==length && Sandbox_TextValid(text);
	if (ok) memcpy(output,text,length+1);
	lua_pop(lua,1); return ok;
}

static bool number(lua_State* lua,int table,const char* key,float* output)
{
	lua_getfield(lua,table,key); bool absent=lua_isnil(lua,-1); lua_pop(lua,1);
	return absent || Sandbox_Number(lua,table,key,output);
}

static bool integer(lua_State* lua,int table,const char* key,int* output,int min,int max)
{
	lua_getfield(lua,table,key); bool absent=lua_isnil(lua,-1);
	bool ok=absent || (lua_isinteger(lua,-1) && lua_tointeger(lua,-1)>=min && lua_tointeger(lua,-1)<=max);
	if (ok && !absent) *output=(int)lua_tointeger(lua,-1);
	lua_pop(lua,1); return ok;
}

static bool boolean(lua_State* lua,int table,const char* key,bool* output)
{
	lua_getfield(lua,table,key); bool ok=lua_isnil(lua,-1) || lua_isboolean(lua,-1);
	if (lua_isboolean(lua,-1)) *output=lua_toboolean(lua,-1);
	lua_pop(lua,1); return ok;
}

static bool color(lua_State* lua,int table,PEColor* color)
{
	lua_getfield(lua,table,"color");
	bool ok=lua_isnil(lua,-1) || (lua_istable(lua,-1) && Sandbox_Number(lua,-1,"r",&color->r) && Sandbox_Number(lua,-1,"g",&color->g) &&
		Sandbox_Number(lua,-1,"b",&color->b) && Sandbox_Number(lua,-1,"a",&color->a) && color->r>=0 && color->r<=1 &&
		color->g>=0 && color->g<=1 && color->b>=0 && color->b<=1 && color->a>=0 && color->a<=1);
	lua_pop(lua,1); return ok;
}

static bool rectangle(lua_State* lua,int table,SandboxPresentationNode* node)
{
	lua_getfield(lua,table,"uv"); int uv=lua_absindex(lua,-1);
	bool ok=lua_isnil(lua,-1) || (lua_istable(lua,-1) && number(lua,uv,"u",&node->u) && number(lua,uv,"v",&node->v) &&
		number(lua,uv,"width",&node->uvWidth) && number(lua,uv,"height",&node->uvHeight));
	lua_pop(lua,1);
	return ok && node->u>=0 && node->v>=0 && node->uvWidth>0 && node->uvHeight>0 && node->u+node->uvWidth<=1 && node->v+node->uvHeight<=1;
}

static bool node(lua_State* lua,int table,SandboxPresentationNode* out)
{
	*out=(SandboxPresentationNode){.width=32,.height=32,.scale=1,.uvWidth=1,.uvHeight=1,.color={1,1,1,1}};
	char type[20]={0},blend[16]="alpha",align[16]="left",image[48]={0};
	if (!lua_istable(lua,table) || !string(lua,table,"type",type,sizeof(type),false) || !string(lua,table,"id",out->id,sizeof(out->id),true) ||
		!string(lua,table,"blend",blend,sizeof(blend),true) || !string(lua,table,"align",align,sizeof(align),true) ||
		!string(lua,table,"image",image,sizeof(image),true) || !string(lua,table,"font",out->font,sizeof(out->font),true) ||
		!string(lua,table,"text",out->text,sizeof(out->text),true)) return false;
	out->type=!strcmp(type,"sprite") ? 0 : !strcmp(type,"text") ? 1 : !strcmp(type,"rectangle") ? 2 : !strcmp(type,"billboard") ? 3 : -1;
	out->blend=!strcmp(blend,"alpha") ? 0 : !strcmp(blend,"add") ? 1 : !strcmp(blend,"multiply") ? 2 : !strcmp(blend,"opaque") ? 3 : -1;
	out->align=!strcmp(align,"left") ? 0 : !strcmp(align,"center") ? 1 : !strcmp(align,"right") ? 2 : -1;
	if (out->type<0 || out->blend<0 || out->align<0 || (image[0] && !Sandbox_ImageHandle(image,&out->image))) return false;
	if ((out->type==0 || out->type==3) && !out->image.generation) return false;
	if (out->type==1 && !Sandbox_Font(out->font)) return false;
	return number(lua,table,"x",&out->x) && number(lua,table,"y",&out->y) && number(lua,table,"z",&out->z) &&
		number(lua,table,"width",&out->width) && number(lua,table,"height",&out->height) && number(lua,table,"scale",&out->scale) &&
		number(lua,table,"rotation",&out->rotation) && number(lua,table,"anchorX",&out->anchorX) && number(lua,table,"anchorY",&out->anchorY) &&
		number(lua,table,"pivotX",&out->pivotX) && number(lua,table,"pivotY",&out->pivotY) && number(lua,table,"wrapWidth",&out->wrapWidth) &&
		integer(lua,table,"view",&out->view,0,4) && integer(lua,table,"layer",&out->layer,-32767,32767) &&
		boolean(lua,table,"depthTest",&out->depthTest) && boolean(lua,table,"depthWrite",&out->depthWrite) && color(lua,table,&out->color) && rectangle(lua,table,out) &&
		out->width>0 && out->height>0 && out->scale>0 && out->scale<=10000 && out->wrapWidth>=0 &&
		out->anchorX>=0 && out->anchorX<=1 && out->anchorY>=0 && out->anchorY<=1 && out->pivotX>=0 && out->pivotX<=1 && out->pivotY>=0 && out->pivotY<=1;
}

static int presentation(lua_State* lua)
{
	if (!Sandbox_MutationAllowed(lua) || !lua_istable(lua,1)) return Sandbox_Result(lua,false,"Presentation requires a callback and bounded node declaration");
	SandboxPresentation* next=lua_newuserdatauv(lua,sizeof(*next),0);
	memset(next,0,sizeof(*next)); next->referenceWidth=640; next->referenceHeight=480;
	char mode[16]="fit";
	bool valid=number(lua,1,"referenceWidth",&next->referenceWidth) && number(lua,1,"referenceHeight",&next->referenceHeight) &&
		string(lua,1,"scaleMode",mode,sizeof(mode),true) && (!strcmp(mode,"fit") || !strcmp(mode,"stretch")) &&
		next->referenceWidth>0 && next->referenceHeight>0;
	next->stretch=!strcmp(mode,"stretch");
	lua_getfield(lua,1,"nodes"); valid=valid && lua_istable(lua,-1) && lua_rawlen(lua,-1)<=SANDBOX_PRESENTATION_NODES;
	if (valid) next->count=(int)lua_rawlen(lua,-1);
	size_t textBytes=0;
	for (int i=0;valid && i<next->count;i++)
	{
		lua_rawgeti(lua,-1,i+1); valid=node(lua,lua_absindex(lua,-1),&next->nodes[i]); lua_pop(lua,1);
		textBytes+=strlen(next->nodes[i].text);
		for (int j=0;valid && next->nodes[i].id[0] && j<i;j++) if (!strcmp(next->nodes[i].id,next->nodes[j].id)) valid=false;
	}
	lua_pop(lua,1); valid=valid && textBytes<=16384;
	if (valid) gSandboxPresentation=*next;
	return Sandbox_Result(lua,valid,valid ? "" : "Invalid presentation node, image/font, duplicate ID, UTF-8, or node/text budget");
}

void Sandbox_AddPresentationNodes(lua_State* lua)
{
	lua_pushcfunction(lua,presentation); lua_setfield(lua,-2,"presentation");
}
