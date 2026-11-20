#include "geometry.h"
#include "engine_limits.h"
#include <lua.h>
#include <stdlib.h>
#include <string.h>

static bool target(lua_State* lua,int* index,int* part)
{
	int group=0; lua_Integer material=lua_isinteger(lua,2) ? lua_tointeger(lua,2) : 0;
	bool valid=Sandbox_MutationAllowed(lua) && lua_type(lua,1)==LUA_TSTRING && Sandbox_ModelFromID(lua_tostring(lua,1),index,&group) && material>0 && material<=gWorld.models[*index].materialCount;
	if (valid) *part=(int)material-1;
	return valid;
}

static bool replace(int index,int part,PEMaterial* next)
{
	PEModel* model=&gWorld.models[index]; PEMaterial* previous=&model->materials[part];
	size_t bytes=model->allocatedBytes-(size_t)previous->width*previous->height*4+(size_t)next->width*next->height*4;
	if (bytes>PE_MAX_ASSET_BYTES) return false;
	size_t total=bytes;
	for (int i=0;i<gWorld.modelCount;i++) if (i!=index) total+=gWorld.models[i].allocatedBytes;
	if (total>Sandbox_LimitsModelBytes()) return false;
	Sandbox_ResetModelGraphics(index); free(previous->rgba);
	*previous=*next; next->rgba=NULL; model->allocatedBytes=bytes;
	return true;
}

static int dimension(lua_State* lua,const char* key)
{
	lua_getfield(lua,3,key);
	lua_Integer value=lua_isinteger(lua,-1) ? lua_tointeger(lua,-1) : 0;
	lua_pop(lua,1); return value>0 && value<=4096 ? (int)value : 0;
}

static int pixels(lua_State* lua)
{
	int index=-1,part=-1;
	bool ok=target(lua,&index,&part) && lua_istable(lua,3);
	PEMaterial next={0};
	if (ok)
	{
		int width=dimension(lua,"width"),height=dimension(lua,"height");
		size_t length=0; lua_getfield(lua,3,"bytes");
		const char* bytes=lua_type(lua,-1)==LUA_TSTRING ? lua_tolstring(lua,-1,&length) : NULL;
		ok=width>0 && height>0 && bytes && length==(size_t)width*height*4 && length<PE_MAX_ASSET_BYTES;
		if (ok)
		{
			next=gWorld.models[index].materials[part]; next.rgba=malloc(length);
			ok=next.rgba!=NULL;
			if (ok)
			{
				memcpy(next.rgba,bytes,length); next.width=(unsigned)width; next.height=(unsigned)height;
				for (size_t i=3;i<length;i+=4) if (next.rgba[i]>0 && next.rgba[i]<255) { next.flags|=PE_MATERIAL_BLEND; break; }
				ok=replace(index,part,&next);
			}
		}
		lua_pop(lua,1);
	}
	free(next.rgba);
	return Sandbox_Result(lua,ok,ok ? "" : "Texture pixels require a material, dimensions 1..4096, exact RGBA8 bytes and available memory");
}

static int encoded(lua_State* lua)
{
	int index=-1,part=-1; char error[256]={0}; size_t length=0;
	const char* bytes=lua_type(lua,3)==LUA_TSTRING ? lua_tolstring(lua,3,&length) : NULL;
	bool ok=target(lua,&index,&part) && bytes && length>0 && length<=PE_MAX_ASSET_BYTES;
	PEModel staged={0};
	if (ok) ok=PEModel_Init(&staged);
	if (ok)
	{
		staged.materialCount=1; staged.materials[0]=gWorld.models[index].materials[part];
		staged.materials[0].rgba=NULL; staged.materials[0].width=staged.materials[0].height=0;
		ok=PEModel_DecodeTexture(&staged,0,(const unsigned char*)bytes,length,error,sizeof(error)) && replace(index,part,&staged.materials[0]);
	}
	PEModel_Dispose(&staged);
	return Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Texture bytes require an encoded PNG/JPEG/TGA and available material memory");
}

void Sandbox_AddTextureDataModule(lua_State* lua)
{
	lua_pushcfunction(lua,pixels); lua_setfield(lua,-2,"texturePixels");
	lua_pushcfunction(lua,encoded); lua_setfield(lua,-2,"textureBytes");
}
