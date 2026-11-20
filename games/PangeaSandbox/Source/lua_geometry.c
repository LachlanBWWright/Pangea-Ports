#include "geometry.h"
#include "animation.h"
#include "engine_limits.h"
#include <lua.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static bool model_id(lua_State* lua,int* index)
{
	int group=0;
	return lua_type(lua,1)==LUA_TSTRING && Sandbox_ModelFromID(lua_tostring(lua,1),index,&group);
}

static int one_based(lua_State* lua,int argument)
{
	lua_Integer value=lua_isinteger(lua,argument) ? lua_tointeger(lua,argument) : 0;
	return value>0 && value<=INT32_MAX ? (int)value-1 : -1;
}

static bool budget(const PEModel* replacement,int slot)
{
	size_t bytes=replacement->allocatedBytes;
	for (int i=0;i<gWorld.modelCount;i++) if (i!=slot) bytes+=gWorld.models[i].allocatedBytes;
	return bytes<=Sandbox_LimitsModelBytes();
}

static int mesh(lua_State* lua)
{
	PEModel model={0}; char error[256]={0}; int index=-1;
	bool ok=Sandbox_MutationAllowed(lua) && Sandbox_ReadMesh(lua,1,&model,error,sizeof(error)) && Sandbox_InstallModel(&model,&index,error,sizeof(error));
	PEModel_Dispose(&model);
	Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Mesh creation requires a mutation callback");
	if (ok)
	{
		char id[64]; Sandbox_ModelID(index,0,id,sizeof(id));
		lua_pushstring(lua,id); lua_setfield(lua,-2,"id");
	}
	return 1;
}

static int update(lua_State* lua)
{
	PEModel next={0}; char error[256]={0}; int index=-1;
	bool ok=Sandbox_MutationAllowed(lua) && model_id(lua,&index) && !strcmp(gWorld.modelPaths[index],"@mesh");
	for (int i=0;ok && i<SANDBOX_ACTORS;i++)
		if (gWorld.actors[i].active && gWorld.actors[i].model==index && Sandbox_AnimationInfo(&gWorld.actors[i],NULL)) ok=false;
	if (ok) ok=Sandbox_ReadMesh(lua,2,&next,error,sizeof(error)) && budget(&next,index);
	if (ok)
	{
		Sandbox_ResetModelGraphics(index);
		PEModel_Dispose(&gWorld.models[index]); gWorld.models[index]=next; memset(&next,0,sizeof(next));
	}
	PEModel_Dispose(&next);
	return Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Update requires a live dynamic mesh and available scene memory");
}

static int material(lua_State* lua)
{
	int index=-1;
	int part=one_based(lua,2);
	bool ok=Sandbox_MutationAllowed(lua) && model_id(lua,&index) && part>=0 && part<gWorld.models[index].materialCount;
	PEMaterial value={0};
	if (ok) { value=gWorld.models[index].materials[part]; ok=Sandbox_ReadMaterial(lua,3,&value); }
	if (ok) gWorld.models[index].materials[part]=value;
	return Sandbox_Result(lua,ok,ok ? "" : "Material requires a live model, one-based material index and valid settings");
}

static int texture(lua_State* lua)
{
	int index=-1; char path[1024],error[256]={0};
	int part=one_based(lua,2);
	size_t length=0; const char* source=lua_type(lua,3)==LUA_TSTRING ? lua_tolstring(lua,3,&length) : NULL;
	bool ok=Sandbox_MutationAllowed(lua) && model_id(lua,&index) && part>=0 && part<gWorld.models[index].materialCount && source && length>0 && length<sizeof(path) && strlen(source)==length && Sandbox_ResolveAsset(source,path,sizeof(path));
	if (ok)
	{
		PEModel* model=&gWorld.models[index];
		PEMaterial previous=model->materials[part];
		PEModel staged={0};
		ok=PEModel_Init(&staged);
		if (ok)
		{
			staged.materialCount=1; staged.materials[0]=previous; staged.materials[0].rgba=NULL;
			staged.materials[0].width=staged.materials[0].height=0;
			ok=PEModel_LoadTexture(&staged,0,path,error,sizeof(error));
			size_t oldBytes=(size_t)previous.width*previous.height*4;
			size_t newBytes=(size_t)staged.materials[0].width*staged.materials[0].height*4;
			PEModel estimated=*model; estimated.allocatedBytes=model->allocatedBytes-oldBytes+newBytes;
			ok=ok && estimated.allocatedBytes<=PE_MAX_ASSET_BYTES && budget(&estimated,index);
			if (ok)
			{
				Sandbox_ResetModelGraphics(index);
				free(previous.rgba); model->materials[part]=staged.materials[0];
				staged.materials[0].rgba=NULL; model->allocatedBytes=estimated.allocatedBytes;
			}
		}
		PEModel_Dispose(&staged);
	}
	return Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Texture requires an allowed PNG/JPEG/TGA path, material and available memory");
}

static int info(lua_State* lua)
{
	int index=-1; bool ok=model_id(lua,&index);
	Sandbox_Result(lua,ok,ok ? "" : "Unknown model");
	if (!ok) return 1;
	const PEModel* model=&gWorld.models[index];
	lua_pushinteger(lua,model->allocatedBytes); lua_setfield(lua,-2,"bytes");
	lua_pushinteger(lua,model->materialCount); lua_setfield(lua,-2,"materials");
	lua_newtable(lua);
	for (int i=0;i<model->meshCount;i++)
	{
		const PEMesh* mesh=&model->meshes[i]; lua_createtable(lua,0,5);
		lua_pushinteger(lua,mesh->vertexCount); lua_setfield(lua,-2,"vertices");
		lua_pushinteger(lua,mesh->indexCount); lua_setfield(lua,-2,"indices");
		lua_pushinteger(lua,mesh->group); lua_setfield(lua,-2,"group");
		lua_pushinteger(lua,mesh->layerCount); lua_setfield(lua,-2,"layers");
		lua_pushinteger(lua,mesh->uvCount); lua_setfield(lua,-2,"uvSets");
		lua_rawseti(lua,-2,i+1);
	}
	lua_setfield(lua,-2,"meshes"); return 1;
}

static void field(lua_State* lua,const char* name,float value)
{
	lua_pushnumber(lua,value); lua_setfield(lua,-2,name);
}

static void boolean_field(lua_State* lua,const char* name,bool value)
{
	lua_pushboolean(lua,value); lua_setfield(lua,-2,name);
}

static int material_info(lua_State* lua)
{
	int index=-1,part=one_based(lua,2);
	bool ok=model_id(lua,&index) && part>=0 && part<gWorld.models[index].materialCount;
	Sandbox_Result(lua,ok,ok ? "" : "Material query requires a live model and one-based material index");
	if (!ok) return 1;
	const PEMaterial* material=&gWorld.models[index].materials[part];
	field(lua,"r",material->color.r); field(lua,"g",material->color.g); field(lua,"b",material->color.b); field(lua,"a",material->color.a);
	field(lua,"offsetU",material->offsetU); field(lua,"offsetV",material->offsetV); field(lua,"rotationUV",material->rotationUV);
	field(lua,"alphaCutoff",material->alphaCutoff);
	field(lua,"scaleU",material->renderFlags&PE_RENDER_UV_SCALE ? material->scaleU : 1);
	field(lua,"scaleV",material->renderFlags&PE_RENDER_UV_SCALE ? material->scaleV : 1);
	field(lua,"width",(float)material->width); field(lua,"height",(float)material->height);
	boolean_field(lua,"textured",material->rgba!=NULL);
	boolean_field(lua,"depthWrite",!(material->renderFlags&PE_RENDER_NO_DEPTH_WRITE));
	boolean_field(lua,"depthTest",!(material->renderFlags&PE_RENDER_NO_DEPTH_TEST));
	boolean_field(lua,"cullBack",material->renderFlags&PE_RENDER_CULL_BACK);
	boolean_field(lua,"unlit",material->renderFlags&PE_RENDER_UNLIT);
	boolean_field(lua,"clampU",material->flags&PE_MATERIAL_CLAMP_U);
	boolean_field(lua,"clampV",material->flags&PE_MATERIAL_CLAMP_V);
	const char* blends[]={"alpha","add","multiply","opaque"};
	lua_pushstring(lua,blends[material->blend<=PE_BLEND_OPAQUE ? material->blend : 0]); lua_setfield(lua,-2,"blend");
	lua_pushstring(lua,material->renderFlags&PE_RENDER_ENV_SPHERE ? "sphere" : "uv"); lua_setfield(lua,-2,"uvMode");
	return 1;
}

static int vertices(lua_State* lua)
{
	int index=-1;
	int meshIndex=one_based(lua,2);
	lua_Integer start=lua_isnoneornil(lua,3) ? 0 : one_based(lua,3);
	lua_Integer count=lua_isnoneornil(lua,4) ? 0 : lua_isinteger(lua,4) ? lua_tointeger(lua,4) : -1;
	bool ok=model_id(lua,&index) && meshIndex>=0 && meshIndex<gWorld.models[index].meshCount && start>=0 && count>=0 && count<=4096;
	const PEMesh* mesh=ok ? &gWorld.models[index].meshes[meshIndex] : NULL;
	if (ok && lua_isnoneornil(lua,4) && (uint64_t)start<=mesh->vertexCount) count=mesh->vertexCount-(uint64_t)start<256 ? mesh->vertexCount-start : 256;
	ok=ok && (uint64_t)start<=mesh->vertexCount && (uint64_t)count<=mesh->vertexCount-(uint64_t)start;
	Sandbox_Result(lua,ok,ok ? "" : "Vertex query requires valid one-based mesh/start and count up to 4096 within the mesh");
	if (!ok) return 1;
	lua_createtable(lua,(int)count,0);
	for (lua_Integer i=0;i<count;i++)
	{
		const PEVertex* v=&mesh->vertices[start+i]; lua_createtable(lua,0,16);
		field(lua,"x",v->position.x); field(lua,"y",v->position.y); field(lua,"z",v->position.z);
		field(lua,"nx",v->normal.x); field(lua,"ny",v->normal.y); field(lua,"nz",v->normal.z);
		field(lua,"u",v->u); field(lua,"v",v->v);
		field(lua,"r",v->color.r); field(lua,"g",v->color.g); field(lua,"b",v->color.b); field(lua,"a",v->color.a);
		for (int layer=0;layer<3;layer++)
		{
			char key[8]; snprintf(key,sizeof(key),"uv%d",layer+2); lua_createtable(lua,0,2);
			field(lua,"x",v->extraUV[layer][0]); field(lua,"y",v->extraUV[layer][1]); lua_setfield(lua,-2,key);
		}
		lua_rawseti(lua,-2,i+1);
	}
	lua_setfield(lua,-2,"vertices"); return 1;
}

static int indices(lua_State* lua)
{
	int index=-1;
	int meshIndex=one_based(lua,2);
	lua_Integer start=lua_isnoneornil(lua,3) ? 0 : one_based(lua,3);
	lua_Integer count=lua_isnoneornil(lua,4) ? 0 : lua_isinteger(lua,4) ? lua_tointeger(lua,4) : -1;
	bool ok=model_id(lua,&index) && meshIndex>=0 && meshIndex<gWorld.models[index].meshCount && start>=0 && count>=0 && count<=12288;
	const PEMesh* mesh=ok ? &gWorld.models[index].meshes[meshIndex] : NULL;
	if (ok && lua_isnoneornil(lua,4) && (uint64_t)start<=mesh->indexCount) count=mesh->indexCount-(uint64_t)start<256 ? mesh->indexCount-start : 256;
	ok=ok && (uint64_t)start<=mesh->indexCount && (uint64_t)count<=mesh->indexCount-(uint64_t)start;
	Sandbox_Result(lua,ok,ok ? "" : "Index query requires valid one-based mesh/start and count up to 12288 within the mesh");
	if (!ok) return 1;
	lua_createtable(lua,(int)count,0);
	for (lua_Integer i=0;i<count;i++) { lua_pushinteger(lua,mesh->indices[start+i]+1); lua_rawseti(lua,-2,i+1); }
	lua_setfield(lua,-2,"indices"); return 1;
}

void Sandbox_AddGeometryModule(lua_State* lua)
{
	Sandbox_AddTextureDataModule(lua);
	lua_pushcfunction(lua,mesh); lua_setfield(lua,-2,"mesh");
	lua_pushcfunction(lua,update); lua_setfield(lua,-2,"updateMesh");
	lua_pushcfunction(lua,material); lua_setfield(lua,-2,"meshMaterial");
	lua_pushcfunction(lua,texture); lua_setfield(lua,-2,"texture");
	lua_pushcfunction(lua,info); lua_setfield(lua,-2,"meshInfo");
	lua_pushcfunction(lua,vertices); lua_setfield(lua,-2,"meshVertices");
	lua_pushcfunction(lua,indices); lua_setfield(lua,-2,"meshIndices");
	lua_pushcfunction(lua,material_info); lua_setfield(lua,-2,"meshMaterialInfo");
}
