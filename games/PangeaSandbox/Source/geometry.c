#include "geometry.h"
#include <lua.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static bool number(lua_State* lua,int table,const char* key,float* output)
{
	lua_getfield(lua,table,key);
	bool valid=lua_isnil(lua,-1) || (lua_type(lua,-1)==LUA_TNUMBER && isfinite(lua_tonumber(lua,-1)) && fabs(lua_tonumber(lua,-1))<=1e7);
	if (valid && !lua_isnil(lua,-1)) *output=(float)lua_tonumber(lua,-1);
	lua_pop(lua,1); return valid;
}

static bool flag(lua_State* lua,int table,const char* key,unsigned int bit,bool inverted,unsigned int* flags)
{
	lua_getfield(lua,table,key);
	bool valid=lua_isnil(lua,-1) || lua_isboolean(lua,-1);
	if (valid && !lua_isnil(lua,-1))
	{
		if ((bool)lua_toboolean(lua,-1)!=inverted) *flags|=bit; else *flags&=~bit;
	}
	lua_pop(lua,1); return valid;
}

bool Sandbox_ReadMaterial(lua_State* lua,int table,PEMaterial* material)
{
	if (!lua_istable(lua,table)) return false;
	table=lua_absindex(lua,table);
	bool valid=number(lua,table,"r",&material->color.r) && number(lua,table,"g",&material->color.g) && number(lua,table,"b",&material->color.b) && number(lua,table,"a",&material->color.a);
	valid=valid && number(lua,table,"offsetU",&material->offsetU) && number(lua,table,"offsetV",&material->offsetV);
	valid=valid && number(lua,table,"rotationUV",&material->rotationUV);
	valid=valid && number(lua,table,"alphaCutoff",&material->alphaCutoff) && material->alphaCutoff>=0 && material->alphaCutoff<=1;
	lua_getfield(lua,table,"scaleU"); bool scale=!lua_isnil(lua,-1); lua_pop(lua,1);
	lua_getfield(lua,table,"scaleV"); scale=scale || !lua_isnil(lua,-1); lua_pop(lua,1);
	if (scale)
	{
		if (!(material->renderFlags&PE_RENDER_UV_SCALE)) material->scaleU=material->scaleV=1;
		material->renderFlags|=PE_RENDER_UV_SCALE;
		valid=valid && number(lua,table,"scaleU",&material->scaleU) && number(lua,table,"scaleV",&material->scaleV);
	}
	valid=valid && flag(lua,table,"depthWrite",PE_RENDER_NO_DEPTH_WRITE,true,&material->renderFlags) && flag(lua,table,"depthTest",PE_RENDER_NO_DEPTH_TEST,true,&material->renderFlags);
	valid=valid && flag(lua,table,"cullBack",PE_RENDER_CULL_BACK,false,&material->renderFlags) && flag(lua,table,"unlit",PE_RENDER_UNLIT,false,&material->renderFlags);
	valid=valid && flag(lua,table,"clampU",PE_MATERIAL_CLAMP_U,false,&material->flags) && flag(lua,table,"clampV",PE_MATERIAL_CLAMP_V,false,&material->flags);
	lua_getfield(lua,table,"blend");
	if (!lua_isnil(lua,-1))
	{
		const char* blend=lua_type(lua,-1)==LUA_TSTRING ? lua_tostring(lua,-1) : "";
		if (!strcmp(blend,"alpha")) material->blend=PE_BLEND_ALPHA;
		else if (!strcmp(blend,"add")) material->blend=PE_BLEND_ADD;
		else if (!strcmp(blend,"multiply")) material->blend=PE_BLEND_MULTIPLY;
		else if (!strcmp(blend,"opaque")) material->blend=PE_BLEND_OPAQUE;
		else valid=false;
	}
	lua_pop(lua,1);
	lua_getfield(lua,table,"uvMode");
	if (!lua_isnil(lua,-1))
	{
		const char* mode=lua_type(lua,-1)==LUA_TSTRING ? lua_tostring(lua,-1) : "";
		if (!strcmp(mode,"sphere")) material->renderFlags|=PE_RENDER_ENV_SPHERE;
		else if (!strcmp(mode,"uv")) material->renderFlags&=~PE_RENDER_ENV_SPHERE;
		else valid=false;
	}
	lua_pop(lua,1);
	if (material->color.a<1) material->flags|=PE_MATERIAL_BLEND;
	return valid;
}

static bool vertex(lua_State* lua,int table,PEVertex* v)
{
	if (!lua_istable(lua,table)) return false;
	table=lua_absindex(lua,table);
	bool ok=number(lua,table,"x",&v->position.x) && number(lua,table,"y",&v->position.y) && number(lua,table,"z",&v->position.z);
	ok=ok && number(lua,table,"nx",&v->normal.x) && number(lua,table,"ny",&v->normal.y) && number(lua,table,"nz",&v->normal.z);
	ok=ok && number(lua,table,"u",&v->u) && number(lua,table,"v",&v->v);
	ok=ok && number(lua,table,"r",&v->color.r) && number(lua,table,"g",&v->color.g) && number(lua,table,"b",&v->color.b) && number(lua,table,"a",&v->color.a);
	for (int layer=0;layer<3;layer++)
	{
		v->extraUV[layer][0]=v->u; v->extraUV[layer][1]=v->v;
		char key[8]; snprintf(key,sizeof(key),"uv%d",layer+2); lua_getfield(lua,table,key);
		if (!lua_isnil(lua,-1)) ok=ok && lua_istable(lua,-1) && number(lua,lua_gettop(lua),"x",&v->extraUV[layer][0]) && number(lua,lua_gettop(lua),"y",&v->extraUV[layer][1]);
		lua_pop(lua,1);
	}
	return ok;
}

static bool materials(lua_State* lua,int table,PEModel* model,PEMesh* mesh)
{
	lua_getfield(lua,table,"materials");
	if (lua_isnil(lua,-1)) { lua_pop(lua,1); return true; }
	if (!lua_istable(lua,-1)) { lua_pop(lua,1); return false; }
	size_t count=lua_rawlen(lua,-1);
	bool ok=count>0 && count<=4;
	for (size_t i=0;ok && i<count;i++)
	{
		PEMaterial* material=&model->materials[i]; material->color=(PEColor){1,1,1,1};
		lua_rawgeti(lua,-1,(lua_Integer)i+1); ok=Sandbox_ReadMaterial(lua,lua_gettop(lua),material); lua_pop(lua,1);
		mesh->materials[i]=(int)i;
	}
	if (ok) { model->materialCount=(int)count; mesh->layerCount=(unsigned)count; mesh->material=0; }
	lua_pop(lua,1); return ok;
}

bool Sandbox_ReadMesh(lua_State* lua,int table,PEModel* output,char* error,size_t capacity)
{
	PEModel next={0}; bool ok=lua_istable(lua,table) && PEModel_Init(&next);
	int top=lua_gettop(lua); table=lua_absindex(lua,table);
	if (ok)
	{
		lua_getfield(lua,table,"vertices"); lua_getfield(lua,table,"indices");
		size_t vertices=lua_istable(lua,-2) ? lua_rawlen(lua,-2) : 0;
		size_t indices=lua_istable(lua,-1) ? lua_rawlen(lua,-1) : 0;
		PEMesh* mesh=vertices>0 && vertices<=1000000 && indices>0 && indices<=6000000 && indices%3==0 ? PEModel_AddMesh(&next,(uint32_t)vertices,(uint32_t)indices/3) : NULL;
		ok=mesh!=NULL;
		for (size_t i=0;ok && i<vertices;i++)
		{
			lua_rawgeti(lua,-2,(lua_Integer)i+1); ok=vertex(lua,lua_gettop(lua),&mesh->vertices[i]); lua_pop(lua,1);
		}
		for (size_t i=0;ok && i<indices;i++)
		{
			lua_rawgeti(lua,-1,(lua_Integer)i+1);
			lua_Integer value=lua_isinteger(lua,-1) ? lua_tointeger(lua,-1) : 0;
			ok=value>0 && (uint64_t)value<=vertices;
			if (ok) mesh->indices[i]=(uint32_t)value-1;
			lua_pop(lua,1);
		}
		lua_pop(lua,2);
		if (ok) { mesh->uvCount=4; ok=materials(lua,table,&next,mesh) && PEModel_Validate(&next); }
	}
	lua_settop(lua,top);
	if (!ok) { PEModel_Dispose(&next); snprintf(error,capacity,"Mesh requires finite vertices, one-based triangle indices and up to four valid materials within 64 MiB"); return false; }
	PEModel_Dispose(output); *output=next; return true;
}
