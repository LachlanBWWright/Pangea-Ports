#include "sandbox.h"
#include "scene_entities.h"
#include <stdio.h>
#include <string.h>

static bool entity_model(const char* alias,char* id,size_t capacity)
{
	if (!strcmp(alias,"box")) { snprintf(id,capacity,"box"); return true; }
	for (int i=0;i<gWorld.modelCount;i++)
	{
		if (!gWorld.models[i].meshCount || strcmp(alias,gSession.assetNames[i])) continue;
		int group=0;
		while (group<PE_MAX_MESHES && !gWorld.models[i].groups[group].present) group++;
		if (group>=PE_MAX_MESHES) return false;
		Sandbox_ModelID(i,group,id,capacity); return true;
	}
	return false;
}

bool Sandbox_SpawnSceneEntities(const PESceneData* scene,char* error,size_t capacity)
{
	for (int i=0;i<scene->entityCount;i++)
	{
		const PESceneEntity* entity=&scene->entities[i];
		char model[128]; PangeaScriptObjectHandle handle={0};
		if (!entity_model(entity->model,model,sizeof(model)) || Sandbox_Spawn(model,entity->position.x,entity->position.y,entity->position.z,&handle)!=PANGEA_SCRIPT_OK)
		{
			snprintf(error,capacity,"Cannot instantiate scene entity '%s'",entity->id); return false;
		}
		SandboxActor* actor=Sandbox_Actor(handle);
		if (!actor) { snprintf(error,capacity,"Scene entity '%s' has no live actor",entity->id); return false; }
		snprintf(actor->sceneEntityID,sizeof(actor->sceneEntityID),"%s",entity->id);
		actor->rotation=entity->rotation; actor->scale=entity->scale; actor->color=entity->color;
		if (!entity->hasBody) continue;
		actor->motion=entity->motion; actor->halfExtents=entity->halfExtents; actor->customBounds=true;
		actor->gravity=entity->gravity; actor->layer=entity->layer; actor->collision=entity->collision;
	}
	return true;
}

bool Sandbox_FindSceneEntity(const char* id,PangeaScriptObjectHandle* handle)
{
	if (!id || !id[0] || !handle) return false;
	for (int i=0;i<SANDBOX_ACTORS;i++)
	{
		SandboxActor* actor=&gWorld.actors[i];
		if (actor->active && !strcmp(actor->sceneEntityID,id) && Sandbox_Actor(actor->handle)==actor)
		{ *handle=actor->handle; return true; }
	}
	return false;
}
