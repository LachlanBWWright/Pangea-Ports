#include "sandbox.h"
#include "effects.h"
#include <math.h>
#include <string.h>

typedef struct
{
	bool active;
	unsigned int generation,random,spawned;
	float remainder;
	SandboxEmitterConfig config;
} Emitter;
static Emitter emitters[SANDBOX_EMITTERS];
static SandboxParticle particles[SANDBOX_PARTICLES];
static unsigned int nextGeneration;

static bool vector_valid(PEVector v,float limit)
{
	return isfinite(v.x) && isfinite(v.y) && isfinite(v.z) && fabsf(v.x)<=limit && fabsf(v.y)<=limit && fabsf(v.z)<=limit;
}

static Emitter* emitter_for(SandboxEmitterHandle handle)
{
	if (!handle.id || handle.id>SANDBOX_EMITTERS) return NULL;
	Emitter* emitter=&emitters[handle.id-1];
	return emitter->active && emitter->generation==handle.generation ? emitter : NULL;
}

bool Sandbox_EmitterCreate(const SandboxEmitterConfig* c,SandboxEmitterHandle* handle)
{
	if (!c || !handle || !vector_valid(c->position,1e7f) || !vector_valid(c->velocity,1e5f) ||
		!vector_valid(c->spread,1e5f) || !vector_valid(c->acceleration,1e5f) ||
		!isfinite(c->size) || c->size<=0 || c->size>10000 || !isfinite(c->lifetime) || c->lifetime<=0 || c->lifetime>60 ||
		!isfinite(c->rate) || c->rate<0 || c->rate>1000 || c->spread.x<0 || c->spread.y<0 || c->spread.z<0) return false;
	float channels[]={c->color.r,c->color.g,c->color.b,c->color.a};
	for (int i=0;i<4;i++) if (!isfinite(channels[i]) || channels[i]<0 || channels[i]>1) return false;
	if (c->owner.id && !Sandbox_Actor(c->owner)) return false;
	for (unsigned int i=0;i<SANDBOX_EMITTERS;i++)
	{
		if (emitters[i].active) continue;
		if (++nextGeneration==0) ++nextGeneration;
		emitters[i]=(Emitter){.active=true,.generation=nextGeneration,.random=c->seed ? c->seed : 1,.config=*c};
		*handle=(SandboxEmitterHandle){i+1,nextGeneration}; return true;
	}
	return false;
}

static float random_signed(Emitter* emitter)
{
	unsigned int x=emitter->random;
	x^=x<<13; x^=x>>17; x^=x<<5; emitter->random=x;
	return (float)(x>>8)*(2.0f/16777215.0f)-1;
}

static bool spawn(Emitter* emitter,unsigned int slot)
{
	const SandboxEmitterConfig* c=&emitter->config;
	PEVector origin=c->position;
	if (c->owner.id)
	{
		SandboxActor* actor=Sandbox_Actor(c->owner);
		if (!actor) return false;
		origin.x+=actor->position.x; origin.y+=actor->position.y; origin.z+=actor->position.z;
	}
	for (int i=0;i<SANDBOX_PARTICLES;i++)
	{
		if (particles[i].active) continue;
		PEVector velocity={c->velocity.x+c->spread.x*random_signed(emitter),c->velocity.y+c->spread.y*random_signed(emitter),c->velocity.z+c->spread.z*random_signed(emitter)};
		particles[i]=(SandboxParticle){.active=true,.emitter=slot,.position=origin,.velocity=velocity,.acceleration=c->acceleration,
			.color=c->color,.size=c->size,.lifetime=c->lifetime};
		emitter->spawned++; return true;
	}
	return false;
}

bool Sandbox_EmitterBurst(SandboxEmitterHandle handle,unsigned int count)
{
	Emitter* emitter=emitter_for(handle);
	if (!emitter || count>SANDBOX_PARTICLES) return false;
	unsigned int available=0;
	for (int i=0;i<SANDBOX_PARTICLES;i++) if (!particles[i].active) available++;
	if (count>available || (emitter->config.owner.id && !Sandbox_Actor(emitter->config.owner))) return false;
	for (unsigned int i=0;i<count;i++) spawn(emitter,handle.id-1);
	return true;
}

bool Sandbox_EmitterStop(SandboxEmitterHandle handle)
{
	Emitter* emitter=emitter_for(handle);
	if (!emitter) return false;
	emitter->active=false;
	for (int i=0;i<SANDBOX_PARTICLES;i++) if (particles[i].emitter==handle.id-1) particles[i].active=false;
	return true;
}

bool Sandbox_EmitterInfo(SandboxEmitterHandle handle,SandboxEmitterInfo* info)
{
	Emitter* emitter=emitter_for(handle);
	if (!emitter || !info) return false;
	*info=(SandboxEmitterInfo){.spawned=emitter->spawned,.emitting=emitter->config.rate>0};
	for (int i=0;i<SANDBOX_PARTICLES;i++) if (particles[i].active && particles[i].emitter==handle.id-1) info->alive++;
	return true;
}

void Sandbox_EffectsStep(float delta)
{
	if (!isfinite(delta) || delta<=0 || delta>1) return;
	for (int i=0;i<SANDBOX_PARTICLES;i++)
	{
		SandboxParticle* p=&particles[i];
		if (!p->active) continue;
		p->age+=delta;
		if (p->age>=p->lifetime) { p->active=false; continue; }
		p->position.x+=p->velocity.x*delta+.5f*p->acceleration.x*delta*delta;
		p->position.y+=p->velocity.y*delta+.5f*p->acceleration.y*delta*delta;
		p->position.z+=p->velocity.z*delta+.5f*p->acceleration.z*delta*delta;
		p->velocity.x+=p->acceleration.x*delta; p->velocity.y+=p->acceleration.y*delta; p->velocity.z+=p->acceleration.z*delta;
	}
	for (unsigned int i=0;i<SANDBOX_EMITTERS;i++)
	{
		Emitter* e=&emitters[i];
		if (!e->active) continue;
		if (e->config.owner.id && !Sandbox_Actor(e->config.owner))
		{ Sandbox_EmitterStop((SandboxEmitterHandle){i+1,e->generation}); continue; }
		e->remainder+=e->config.rate*delta;
		unsigned int count=(unsigned int)floorf(e->remainder); e->remainder-=count;
		for (unsigned int n=0;n<count;n++) if (!spawn(e,i)) break;
	}
}

void Sandbox_EffectsReset(void)
{
	memset(emitters,0,sizeof(emitters)); memset(particles,0,sizeof(particles));
}

const SandboxParticle* Sandbox_EffectParticles(void) { return particles; }
