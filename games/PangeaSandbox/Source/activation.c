#include "sandbox.h"
#include "activation.h"
#include <math.h>
#include <string.h>

static bool matches(PangeaScriptObjectHandle handle,const char* tag)
{
	if (!tag || !*tag) return true;
	for (int i=0;i<PangeaScript_GetObjectTagCount(handle);i++)
	{
		const char* candidate=PangeaScript_GetObjectTag(handle,i);
		if (candidate && !strcmp(candidate,tag)) return true;
	}
	return false;
}

bool Sandbox_ActivateRadius(PEVector center,float radius,float hysteresis,const char* tag,SandboxActivationChanges* changes)
{
	if (!changes || !isfinite(center.x) || !isfinite(center.y) || !isfinite(center.z) ||
		!isfinite(radius) || !isfinite(hysteresis) || radius<=0 || hysteresis<0 || radius+hysteresis>1e7f) return false;
	changes->activatedCount=changes->deactivatedCount=0;
	PangeaScriptObjectHandle candidates[SANDBOX_ACTORS]; int count=0;
	for (int i=0;i<SANDBOX_ACTORS;i++)
		if (gWorld.actors[i].active) candidates[count++]=gWorld.actors[i].handle;
	for (int i=0;i<count;i++)
	{
		PangeaScriptObjectHandle handle=candidates[i];
		SandboxActor* actor=Sandbox_Actor(handle);
		if (!actor || !matches(handle,tag)) continue;
		double dx=(double)actor->position.x-center.x,dy=(double)actor->position.y-center.y,dz=(double)actor->position.z-center.z;
		double threshold=radius+(actor->enabled ? hysteresis : 0);
		bool enabled=dx*dx+dy*dy+dz*dz<=threshold*threshold;
		if (enabled==actor->enabled) continue;
		if (!PangeaScript_SetObjectActive(handle,enabled)) return false;
		if (enabled) changes->activated[changes->activatedCount++]=handle;
		else changes->deactivated[changes->deactivatedCount++]=handle;
	}
	return true;
}
