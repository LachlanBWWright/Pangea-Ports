#include "sandbox.h"
#include "animation.h"
#include "audio.h"
#include "effects.h"
#include "engine_limits.h"
#include "attachments.h"
#include "camera.h"
#include "collision_state.h"
#include "presentation.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

SandboxSession gSession={.currentScene=-1,.pendingScene=-1,.generation=1};
static uint32_t nextModelVersion=1;

uint32_t Sandbox_NextModelVersion(void)
{
	uint32_t version=nextModelVersion++;
	if (!nextModelVersion) nextModelVersion=1;
	return version;
}

PangeaScriptStatus Sandbox_DispatchObjects(const PangeaScriptFrameContext* frame)
{
	PangeaScriptObjectHandle handles[SANDBOX_ACTORS];
	int count=0;
	for (int i=0;i<SANDBOX_ACTORS;i++)
		if (gWorld.actors[i].active) handles[count++]=gWorld.actors[i].handle;
	for (int i=0;i<count;i++)
	{
		void* native=NULL;
		if (!PangeaScript_GetObjectNativeObject(handles[i],&native)) continue;
		SandboxActor* actor=native;
		actor->visualOffset=(PEVector){0};
		bool enabled=false;
		if (!PangeaScript_GetObjectActive(handles[i],&enabled) || !enabled) continue;
		PangeaScriptObjectFrameResult result={0};
		PangeaScriptStatus status=PangeaScript_CallObjectFrame(handles[i],frame,&result);
		if (status!=PANGEA_SCRIPT_OK) return status;
		if (!PangeaScript_ObjectExists(handles[i])) continue;
		if (result.hasPositionOffset) actor->visualOffset=(PEVector){result.positionOffset.x,result.positionOffset.y,result.positionOffset.z};
	}
	return PANGEA_SCRIPT_OK;
}

bool Sandbox_Sample(float x,float z,PangeaScriptTerrainSample* sample)
{
	memset(sample,0,sizeof(*sample));
	PEVector normal;
	bool valid=PETerrain_Sample(&gWorld.terrain,x,z,&sample->height,&normal);
	if (valid) sample->normal=(PangeaScriptVector3){normal.x,normal.y,normal.z};
	return valid;
}

void Sandbox_Update(float delta)
{
	Sandbox_Physics(delta);
}

void Sandbox_Clear(void)
{
	Sandbox_ResetSceneGraphics();
	Sandbox_RenderPresentationReset();
	Sandbox_AudioClear();
	Sandbox_EffectsReset();
	Sandbox_AnimationReset();
	Sandbox_ClearAttachments();
	Sandbox_CollisionReset();
	Sandbox_CamerasReset();
	Sandbox_PresentationReset();
	for (int i=0;i<SANDBOX_ACTORS;i++)
		if (gWorld.actors[i].active && PangeaScript_ObjectExists(gWorld.actors[i].handle)) PangeaScript_UnregisterObject(gWorld.actors[i].handle);
	memset(gWorld.actors,0,sizeof(gWorld.actors));
	Sandbox_InvalidateTerrain();
	PETerrain_Dispose(&gWorld.terrain);
	for (int i=0;i<gWorld.modelCount;i++) PEModel_Dispose(&gWorld.models[i]);
	gWorld.modelCount=0;
	gWorld.previewModel=-1;
	memset(gWorld.modelPaths,0,sizeof(gWorld.modelPaths));
}

bool Sandbox_LoadModel(const char* path,int* index,char* error,size_t capacity)
{
	return Sandbox_LoadModelInto(&gWorld,path,index,error,capacity);
}

bool Sandbox_LoadModelInto(SandboxWorld* world,const char* path,int* index,char* error,size_t capacity)
{
	int slot=0;
	while (slot<Sandbox_LimitsModels() && world->models[slot].meshCount) slot++;
	if (slot>=Sandbox_LimitsModels()) { snprintf(error,capacity,"Model capacity reached"); return false; }
	const char* suffix=strrchr(path,'.');
	if (!suffix) { snprintf(error,capacity,"Model path requires .bg3d or .3dmf"); return false; }
	PEModel* model=&world->models[slot];
	bool loaded=false;
	if (!SDL_strcasecmp(suffix,".3dmf")) loaded=PEModel_Load3DMF(path,model,error,capacity);
	else if (!SDL_strcasecmp(suffix,".bg3d"))
	{
		FILE* file=fopen(path,"rb");
		if (!file) { snprintf(error,capacity,"Cannot open model %s",path); return false; }
		bool sized=fseek(file,0,SEEK_END)==0;
		long length=sized ? ftell(file) : -1;
		rewind(file);
		unsigned char* bytes=length>0 && length<=PE_MAX_ASSET_BYTES ? malloc((size_t)length) : NULL;
		if (bytes && fread(bytes,1,length,file)==(size_t)length) loaded=PEModel_DecodeBG3D(bytes,length,model,error,capacity);
		else snprintf(error,capacity,"Model read failed or exceeded its 64 MiB budget");
		free(bytes);
		fclose(file);
	}
	else snprintf(error,capacity,"Unsupported model format: %s",suffix);
	if (loaded)
	{
		size_t bytes=model->allocatedBytes;
		for (int i=0;i<world->modelCount;i++) if (i!=slot) bytes+=world->models[i].allocatedBytes;
		if (bytes>Sandbox_LimitsModelBytes())
		{
			PEModel_Dispose(model);
			snprintf(error,capacity,"Scene model memory exceeds its configured budget");
			return false;
		}
		world->modelVersions[slot]=Sandbox_NextModelVersion();
		snprintf(world->modelPaths[slot],sizeof(world->modelPaths[slot]),"%s",path);
		*index=slot;
		world->previewModel=slot;
		if (slot>=world->modelCount) world->modelCount=slot+1;
	}
	return loaded;
}

bool Sandbox_InstallModel(PEModel* owned,int* index,char* error,size_t capacity)
{
	if (!owned || !index || !PEModel_Validate(owned))
	{ snprintf(error,capacity,"Cannot install invalid model geometry"); return false; }
	int slot=0;
	while (slot<Sandbox_LimitsModels() && gWorld.models[slot].meshCount) slot++;
	if (slot>=Sandbox_LimitsModels()) { snprintf(error,capacity,"Model capacity reached"); return false; }
	size_t bytes=owned->allocatedBytes;
	for (int i=0;i<gWorld.modelCount;i++) bytes+=gWorld.models[i].allocatedBytes;
	if (bytes>Sandbox_LimitsModelBytes()) { snprintf(error,capacity,"Scene model memory exceeds its configured budget"); return false; }
	Sandbox_ResetModelGraphics(slot);
	gWorld.models[slot]=*owned; memset(owned,0,sizeof(*owned));
	gWorld.modelVersions[slot]=Sandbox_NextModelVersion();
	snprintf(gWorld.modelPaths[slot],sizeof(gWorld.modelPaths[slot]),"@mesh");
	gWorld.previewModel=slot;
	if (slot>=gWorld.modelCount) gWorld.modelCount=slot+1;
	*index=slot;
	return true;
}

void Sandbox_ModelID(int index,int group,char* output,size_t capacity)
{
	snprintf(output,capacity,"model:%d:%d@%u",index,group,gWorld.modelVersions[index]);
}

static bool id_number(const char** cursor,unsigned long maximum,unsigned long* value)
{
	if (**cursor<'0' || **cursor>'9') return false;
	char* end=NULL; errno=0; *value=strtoul(*cursor,&end,10);
	if (errno || *value>maximum) return false;
	*cursor=end; return true;
}

bool Sandbox_ModelFromID(const char* id,int* index,int* group)
{
	if (strncmp(id,"model:",6)) return false;
	const char* cursor=id+6; unsigned long slot,part,version;
	if (!id_number(&cursor,SANDBOX_MODELS-1,&slot) || *cursor++!=':' || !id_number(&cursor,PE_MAX_MESHES-1,&part) ||
		*cursor++!='@' || !id_number(&cursor,UINT32_MAX,&version) || *cursor || !version || slot>=(unsigned)gWorld.modelCount || version!=gWorld.modelVersions[slot]) return false;
	*index=(int)slot; *group=(int)part;
	PEVector min,max;
	return PEModel_GroupBounds(&gWorld.models[*index],*group,&min,&max);
}

bool Sandbox_ReleaseModel(int index,char* error,size_t capacity)
{
	if (index<0 || index>=gWorld.modelCount || !gWorld.models[index].meshCount) return false;
	for (int i=0;i<SANDBOX_ACTORS;i++) if (gWorld.actors[i].active && gWorld.actors[i].model==index)
	{ snprintf(error,capacity,"Delete model instances before releasing their asset"); return false; }
	Sandbox_ResetModelGraphics(index);
	PEModel_Dispose(&gWorld.models[index]);
	gWorld.modelPaths[index][0]='\0';
	if (gWorld.previewModel==index) gWorld.previewModel=-1;
	gSession.assetNames[index][0]='\0';
	while (gWorld.modelCount && !gWorld.models[gWorld.modelCount-1].meshCount) gWorld.modelCount--;
	return true;
}
