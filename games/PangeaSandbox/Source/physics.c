#include "sandbox.h"
#include "attachments.h"
#include "collision_state.h"
#include <math.h>

static PangeaScriptBounds initialBounds[SANDBOX_ACTORS];
static bool hadBounds[SANDBOX_ACTORS];

static PangeaScriptStatus sweep(const PangeaScriptBounds* bounds,const PangeaScriptVector3* delta,
	unsigned mask,PangeaScriptObjectHandle ignore,PangeaScriptCollisionHit* output)
{
	PangeaScriptStatus status=PangeaScript_SweepBoxResult(bounds,delta,Sandbox_CollisionMask(mask),ignore,output);
	if (status!=PANGEA_SCRIPT_OK || mask==1 || !(mask&1)) return status;
	const char* categories[]={"terrain","fence"};
	for (int i=0;i<2;i++)
	{
		PangeaScriptCollisionHit hit={0}; status=PangeaScript_SweepBoxResult(bounds,delta,categories[i],ignore,&hit);
		if (status!=PANGEA_SCRIPT_OK) return status;
		if (hit.surface && (!output->surface || hit.fraction<output->fraction)) *output=hit;
	}
	return PANGEA_SCRIPT_OK;
}

static bool swept_overlap(const PangeaScriptBounds* a,const PangeaScriptBounds* endA,
	const PangeaScriptBounds* b,const PangeaScriptBounds* endB)
{
	float low=0,high=1;
	float amin[]={a->min.x,a->min.y,a->min.z},amax[]={a->max.x,a->max.y,a->max.z};
	float bmin[]={b->min.x,b->min.y,b->min.z},bmax[]={b->max.x,b->max.y,b->max.z};
	float velocity[]={endA->min.x-a->min.x-endB->min.x+b->min.x,
		endA->min.y-a->min.y-endB->min.y+b->min.y,endA->min.z-a->min.z-endB->min.z+b->min.z};
	for (int axis=0;axis<3;axis++)
	{
		if (fabsf(velocity[axis])<.000001f) { if (amax[axis]<bmin[axis] || amin[axis]>bmax[axis]) return false; continue; }
		float enter=(bmin[axis]-amax[axis])/velocity[axis],exit=(bmax[axis]-amin[axis])/velocity[axis];
		if (enter>exit) { float swap=enter; enter=exit; exit=swap; }
		low=fmaxf(low,enter); high=fminf(high,exit); if (low>high) return false;
	}
	return true;
}

static void carry_actor(SandboxActor* actor,SandboxActor* platform)
{
	if (!actor->grounded || !platform || !platform->enabled) return;
	PEVector carry=platform->platformDelta;
	if (carry.x==0 && carry.y==0 && carry.z==0) return;
	PangeaScriptBounds bounds; PangeaScriptCollisionHit hit={0};
	if (!PangeaScript_GetObjectBounds(actor->handle,&bounds)) return;
	PangeaScriptVector3 delta={carry.x,carry.y,carry.z};
	bool collision=platform->collision;
	/* The supporting collider has already moved; sweep its rider against the rest of the world. */
	platform->collision=false;
	PangeaScriptStatus status=sweep(&bounds,&delta,actor->collisionMask,actor->handle,&hit);
	platform->collision=collision;
	if (status!=PANGEA_SCRIPT_OK) return;
	float distance=sqrtf(carry.x*carry.x+carry.y*carry.y+carry.z*carry.z);
	float fraction=hit.surface && distance>0 ? fmaxf(0,hit.fraction-.001f/distance) : 1;
	actor->position.x+=carry.x*fraction; actor->position.y+=carry.y*fraction; actor->position.z+=carry.z*fraction;
	if (hit.surface) Sandbox_ContactRecord(actor->handle,hit.object,(PEVector){hit.normal.x,hit.normal.y,hit.normal.z},false);
}

static void advance(SandboxActor* actor,float delta)
{
	SandboxActor* platform=Sandbox_Actor(actor->groundObject);
	carry_actor(actor,platform);
	actor->grounded=false; actor->groundObject=(PangeaScriptObjectHandle){0}; actor->contactNormal=(PEVector){0};
	PEVector gravity=actor->vectorGravity ? actor->gravityVector : (PEVector){0,actor->gravity,0};
	actor->velocity.x+=gravity.x*delta; actor->velocity.y+=gravity.y*delta; actor->velocity.z+=gravity.z*delta;
	PangeaScriptVector3 remaining={actor->velocity.x*delta,actor->velocity.y*delta,actor->velocity.z*delta};
	if (!actor->collisionMask)
	{
		actor->position.x+=remaining.x; actor->position.y+=remaining.y; actor->position.z+=remaining.z; return;
	}
	for (int pass=0;pass<3;pass++)
	{
		PangeaScriptBounds bounds;
		if (!PangeaScript_GetObjectBounds(actor->handle,&bounds)) return;
		PangeaScriptCollisionHit hit={0};
		if (sweep(&bounds,&remaining,actor->collisionMask,actor->handle,&hit)!=PANGEA_SCRIPT_OK) return;
		float distance=sqrtf(remaining.x*remaining.x+remaining.y*remaining.y+remaining.z*remaining.z);
		float fraction=hit.surface && distance>0 ? fmaxf(0,hit.fraction-.001f/distance) : 1;
		actor->position.x+=remaining.x*fraction; actor->position.y+=remaining.y*fraction; actor->position.z+=remaining.z*fraction;
		if (!hit.surface) return;
		actor->contactNormal=(PEVector){hit.normal.x,hit.normal.y,hit.normal.z};
		Sandbox_ContactRecord(actor->handle,hit.object,actor->contactNormal,false);
		PEVector up=actor->groundUp;
		if (up.x==0 && up.y==0 && up.z==0) up.y=1;
		if (hit.normal.x*up.x+hit.normal.y*up.y+hit.normal.z*up.z>actor->groundThreshold)
		{ actor->grounded=true; actor->groundObject=hit.object; }
		remaining.x*=1-hit.fraction; remaining.y*=1-hit.fraction; remaining.z*=1-hit.fraction;
		float inward=remaining.x*hit.normal.x+remaining.y*hit.normal.y+remaining.z*hit.normal.z;
		if (inward>=0) return;
		remaining.x-=inward*hit.normal.x; remaining.y-=inward*hit.normal.y; remaining.z-=inward*hit.normal.z;
		float velocity=actor->velocity.x*hit.normal.x+actor->velocity.y*hit.normal.y+actor->velocity.z*hit.normal.z;
		if (velocity<0)
		{
			actor->velocity.x-=(1+actor->restitution)*velocity*hit.normal.x;
			actor->velocity.y-=(1+actor->restitution)*velocity*hit.normal.y;
			actor->velocity.z-=(1+actor->restitution)*velocity*hit.normal.z;
			float normalSpeed=actor->velocity.x*hit.normal.x+actor->velocity.y*hit.normal.y+actor->velocity.z*hit.normal.z;
			float drag=fmaxf(0,1-actor->friction*delta*60);
			actor->velocity.x=normalSpeed*hit.normal.x+(actor->velocity.x-normalSpeed*hit.normal.x)*drag;
			actor->velocity.y=normalSpeed*hit.normal.y+(actor->velocity.y-normalSpeed*hit.normal.y)*drag;
			actor->velocity.z=normalSpeed*hit.normal.z+(actor->velocity.z-normalSpeed*hit.normal.z)*drag;
		}
	}
}

static void integrate(SandboxActor* a,float delta)
{
	if (!a->active || !a->enabled || a->motion==2 || Sandbox_IsAttached(a)) return;
	PangeaScriptVector3 kinematic;
	if (PangeaScript_GetObjectKinematicDelta(a->handle,&kinematic)) return;
	if (a->motion==1 && a->collision && !a->sensor) { advance(a,delta); return; }
	if (a->motion==1)
	{
		PEVector gravity=a->vectorGravity ? a->gravityVector : (PEVector){0,a->gravity,0};
		a->velocity.x+=gravity.x*delta; a->velocity.y+=gravity.y*delta; a->velocity.z+=gravity.z*delta;
	}
	a->position.x+=a->velocity.x*delta; a->position.y+=a->velocity.y*delta; a->position.z+=a->velocity.z*delta;
}

void Sandbox_Physics(float delta)
{
	Sandbox_ContactBegin();
	for (int i=0;i<SANDBOX_ACTORS;i++)
	{
		SandboxActor* actor=&gWorld.actors[i];
		hadBounds[i]=actor->active && actor->enabled && actor->collision && PangeaScript_GetObjectBounds(actor->handle,&initialBounds[i]);
		actor->platformDelta=(PEVector){actor->velocity.x*delta,actor->velocity.y*delta,actor->velocity.z*delta};
		PangeaScriptVector3 scripted;
		if (actor->active && PangeaScript_GetObjectKinematicDelta(actor->handle,&scripted)) actor->platformDelta=(PEVector){scripted.x,scripted.y,scripted.z};
	}
	for (int motion=0;motion<2;motion++)
		for (int i=0;i<SANDBOX_ACTORS;i++) if (gWorld.actors[i].motion==motion) integrate(&gWorld.actors[i],delta);
	for (int i=0;i<SANDBOX_ACTORS;i++)
	{
		SandboxActor* actor=&gWorld.actors[i]; PangeaScriptBounds bounds;
		if (!actor->active || !actor->enabled || !actor->collision || (!actor->sensor && actor->layer!=2) || !PangeaScript_GetObjectBounds(actor->handle,&bounds)) continue;
		for (int j=0;j<SANDBOX_ACTORS;j++)
		{
			const SandboxActor* other=&gWorld.actors[j]; PangeaScriptBounds otherBounds;
			if (j==i || !hadBounds[i] || !hadBounds[j] || !(actor->collisionMask&other->layer) || !PangeaScript_GetObjectBounds(other->handle,&otherBounds)) continue;
			if (swept_overlap(&initialBounds[i],&bounds,&initialBounds[j],&otherBounds)) Sandbox_ContactRecord(actor->handle,other->handle,(PEVector){0},true);
		}
	}
	Sandbox_ContactEnd();
}
