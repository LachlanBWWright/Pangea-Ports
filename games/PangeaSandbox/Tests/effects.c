#include "sandbox.h"
#include "effects.h"
#include <assert.h>
#include <math.h>

int main(void)
{
	SandboxEmitterConfig config={.velocity={2,4,6},.spread={1,2,3},.acceleration={0,-10,0},.color={1,.5f,.25f,1},.size=4,.lifetime=1,.rate=0,.seed=17};
	SandboxEmitterHandle first,second;
	Sandbox_EffectsReset();
	assert(Sandbox_EmitterCreate(&config,&first)); assert(Sandbox_EmitterBurst(first,1));
	SandboxParticle original=Sandbox_EffectParticles()[0];
	Sandbox_EffectsStep(.25f);
	const SandboxParticle* p=&Sandbox_EffectParticles()[0];
	assert(fabsf(p->position.y-(original.velocity.y*.25f-.3125f))<.0001f);
	assert(fabsf(p->velocity.y-(original.velocity.y-2.5f))<.0001f);
	Sandbox_EffectsReset(); assert(!Sandbox_EmitterBurst(first,1));
	assert(Sandbox_EmitterCreate(&config,&second)); assert(second.generation!=first.generation);
	assert(Sandbox_EmitterBurst(second,1));
	p=&Sandbox_EffectParticles()[0];
	assert(p->velocity.x==original.velocity.x && p->velocity.y==original.velocity.y && p->velocity.z==original.velocity.z);
	Sandbox_EffectsStep(.5f); Sandbox_EffectsStep(.5f);
	SandboxEmitterInfo info;
	assert(Sandbox_EmitterInfo(second,&info) && info.alive==0 && info.spawned==1);
	assert(Sandbox_EmitterBurst(second,SANDBOX_PARTICLES));
	assert(!Sandbox_EmitterBurst(second,1));
	assert(Sandbox_EmitterInfo(second,&info) && info.alive==SANDBOX_PARTICLES && info.spawned==SANDBOX_PARTICLES+1);
	assert(Sandbox_EmitterStop(second)); assert(!Sandbox_EmitterInfo(second,&info));
	config.rate=10;
	assert(Sandbox_EmitterCreate(&config,&second)); Sandbox_EffectsStep(.25f); Sandbox_EffectsStep(.25f);
	assert(Sandbox_EmitterInfo(second,&info) && info.alive==5 && info.spawned==5 && info.emitting);
	for (int i=1;i<SANDBOX_EMITTERS;i++) assert(Sandbox_EmitterCreate(&config,&first));
	assert(!Sandbox_EmitterCreate(&config,&first));
	Sandbox_EffectsReset();
	config.rate=NAN; assert(!Sandbox_EmitterCreate(&config,&first));
	config.rate=0; config.color.a=2; assert(!Sandbox_EmitterCreate(&config,&first));
	config.color.a=1; config.spread.x=-1; assert(!Sandbox_EmitterCreate(&config,&first));
	config.spread.x=1; config.owner=(PangeaScriptObjectHandle){1,17}; assert(!Sandbox_EmitterCreate(&config,&first));
	return 0;
}
