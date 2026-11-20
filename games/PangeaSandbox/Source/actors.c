#include "sandbox.h"
#include "animation.h"
#include "attachments.h"
#include "engine_limits.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <float.h>

#define VECTOR_GETTER(name,field) static bool name(void* object,PangeaScriptVector3* out) { SandboxActor* a=object; *out=(PangeaScriptVector3){a->field.x,a->field.y,a->field.z}; return a->active; }
#define VECTOR_SETTER(name,field) static bool name(void* object,const PangeaScriptVector3* v) { SandboxActor* a=object; a->field=(PEVector){v->x,v->y,v->z}; return a->active; }
VECTOR_GETTER(get_position,position)
VECTOR_GETTER(get_velocity,velocity)
VECTOR_GETTER(get_rotation,rotation)
VECTOR_SETTER(set_position,position)
VECTOR_SETTER(set_velocity,velocity)
VECTOR_SETTER(set_rotation,rotation)
static bool get_scale(void* object,float* out) { *out=((SandboxActor*)object)->scale; return true; }
static bool set_scale(void* object,float value) { ((SandboxActor*)object)->scale=value; return true; }
static bool get_health(void* object,float* out) { *out=((SandboxActor*)object)->health; return true; }
static bool set_health(void* object,float value) { ((SandboxActor*)object)->health=value; return true; }
static bool delete_actor(void* object) { SandboxActor* actor=object; Sandbox_ForgetAttachments(actor); Sandbox_AnimationForget(actor); actor->active=false; return true; }
static bool get_active(void* object,bool* out) { SandboxActor* a=object; *out=a->enabled; return a->active; }
static bool set_active(void* object,bool value) { SandboxActor* a=object; a->enabled=value; return a->active; }
static bool get_collision(void* object,bool* out) { SandboxActor* a=object; *out=a->collision && !a->sensor; return a->active; }
static bool set_collision(void* object,bool value) { SandboxActor* a=object; a->collision=value; return a->active; }
static bool get_opacity(void* object,float* out) { SandboxActor* a=object; *out=a->color.a; return a->active; }
static bool set_opacity(void* object,float value) { SandboxActor* a=object; a->color.a=value; return a->active; }
static bool get_bounds(void* object,PangeaScriptBounds* out)
{
	SandboxActor* a=object;
	PEVector min={-a->halfExtents.x,-a->halfExtents.y,-a->halfExtents.z},max=a->halfExtents;
	if (a->model>=0 && (!a->customBounds || a->meshCollision) && !PEModel_GroupBounds(&gWorld.models[a->model],a->group,&min,&max)) return false;
	out->min=(PangeaScriptVector3){FLT_MAX,FLT_MAX,FLT_MAX}; out->max=(PangeaScriptVector3){-FLT_MAX,-FLT_MAX,-FLT_MAX};
	float matrix[16];
	Sandbox_ActorWorldMatrix(a,matrix);
	for (int i=0;i<8;i++)
	{
		float px=i&1 ? max.x : min.x,py=i&2 ? max.y : min.y,pz=i&4 ? max.z : min.z;
		float x=matrix[0]*px+matrix[4]*py+matrix[8]*pz+matrix[12];
		float y=matrix[1]*px+matrix[5]*py+matrix[9]*pz+matrix[13];
		float z=matrix[2]*px+matrix[6]*py+matrix[10]*pz+matrix[14];
		out->min.x=fminf(out->min.x,x); out->min.y=fminf(out->min.y,y); out->min.z=fminf(out->min.z,z);
		out->max.x=fmaxf(out->max.x,x); out->max.y=fmaxf(out->max.y,y); out->max.z=fmaxf(out->max.z,z);
	}
	return true;
}

PangeaScriptStatus Sandbox_Spawn(const char* id,float x,float y,float z,PangeaScriptObjectHandle* handle)
{
	int model=-1,group=0;
	if (strncmp(id,"model:",6)==0)
	{
		if (!Sandbox_ModelFromID(id,&model,&group)) return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	else if (strcmp(id,"box")) return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	static const PangeaScriptObjectOps ops={.getPosition=get_position,.setPosition=set_position,.getVelocity=get_velocity,.setVelocity=set_velocity,
		.getRotation=get_rotation,.setRotation=set_rotation,.getScale=get_scale,.setScale=set_scale,.getHealth=get_health,.setHealth=set_health,
		.getBounds=get_bounds,.deleteObject=delete_actor,.getActive=get_active,.setActive=set_active,
		.getCollisionEnabled=get_collision,.setCollisionEnabled=set_collision,.getOpacity=get_opacity,.setOpacity=set_opacity};
	for (int i=0;i<Sandbox_LimitsActors();i++)
	{
		SandboxActor* a=&gWorld.actors[i];
		if (a->active) continue;
		*a=(SandboxActor){.active=true,.enabled=true,.position={x,y,z},.scale=1,.health=1,.model=model,.group=group,
			.halfExtents={.5f,.5f,.5f},.layer=1,.color={.95f,.65f,.2f,1}};
		a->collisionMask=1; a->groundUp=(PEVector){0,1,0}; a->groundThreshold=.5f;
		if (model>=0) a->color=(PEColor){1,1,1,1};
		PangeaScriptObjectRegistration registration={.nativeObject=a,.ops=&ops,.objectType=id,.capabilityLevel=PANGEA_SCRIPT_CAPABILITY_FULL};
		PangeaScriptStatus status=PangeaScript_RegisterObject(&registration,handle);
		if (status!=PANGEA_SCRIPT_OK) a->active=false; else a->handle=*handle;
		return status;
	}
	return PANGEA_SCRIPT_BUDGET_EXCEEDED;
}

SandboxActor* Sandbox_Actor(PangeaScriptObjectHandle handle)
{
	void* native=NULL;
	if (!PangeaScript_GetObjectNativeObject(handle,&native)) return NULL;
	for (int i=0;i<SANDBOX_ACTORS;i++) if (native==&gWorld.actors[i] && gWorld.actors[i].active) return &gWorld.actors[i];
	return NULL;
}
