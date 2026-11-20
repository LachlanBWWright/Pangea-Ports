#include "sandbox.h"
#include <math.h>

static bool intersects(const PangeaScriptBounds* a,const PangeaScriptBounds* b)
{
	return a->min.x<=b->max.x && a->max.x>=b->min.x && a->min.y<=b->max.y && a->max.y>=b->min.y && a->min.z<=b->max.z && a->max.z>=b->min.z;
}

bool Sandbox_Overlap(const PangeaScriptBounds* bounds,unsigned int mask,PangeaScriptObjectHandle* results,int capacity,int* count)
{
	*count=0;
	for (int i=0;i<SANDBOX_ACTORS;i++)
	{
		const SandboxActor* actor=&gWorld.actors[i]; PangeaScriptBounds box;
		if (!actor->active || !actor->enabled || !actor->collision || !(actor->layer&mask)) continue;
		if (!PangeaScript_GetObjectBounds(actor->handle,&box) || !intersects(bounds,&box)) continue;
		if (*count<capacity) results[*count]=actor->handle;
		(*count)++;
	}
	return true;
}

static PangeaScriptVector3 point(unsigned int x,unsigned int z)
{
	const PETerrain* terrain=&gWorld.terrain;
	return (PangeaScriptVector3){x*terrain->config.sizeX/(terrain->config.samplesX-1),
		terrain->heights[z*terrain->config.samplesX+x],z*terrain->config.sizeZ/(terrain->config.samplesZ-1)};
}

bool Sandbox_Geometry(const PangeaScriptBounds* bounds,PangeaScriptSurface surface,PangeaScriptGeometryVisitor visitor,void* context)
{
	if (surface==PANGEA_SCRIPT_SURFACE_FENCE) return true;
	const PETerrainConfig* c=&gWorld.terrain.config;
	if (!gWorld.terrain.heights || bounds->max.x<0 || bounds->max.z<0 || bounds->min.x>c->sizeX || bounds->min.z>c->sizeZ) return true;
	unsigned int x0=fminf(c->samplesX-2,fmaxf(0,floorf(bounds->min.x/c->sizeX*(c->samplesX-1))));
	unsigned int x1=fminf(c->samplesX-2,fmaxf(0,floorf(bounds->max.x/c->sizeX*(c->samplesX-1))));
	unsigned int z0=fminf(c->samplesZ-2,fmaxf(0,floorf(bounds->min.z/c->sizeZ*(c->samplesZ-1))));
	unsigned int z1=fminf(c->samplesZ-2,fmaxf(0,floorf(bounds->max.z/c->sizeZ*(c->samplesZ-1))));
	for (unsigned int z=z0;z<=z1;z++) for (unsigned int x=x0;x<=x1;x++)
	{
		PangeaScriptTriangle a={.surface=PANGEA_SCRIPT_SURFACE_TERRAIN,.oneSided=true,.vertices={point(x,z),point(x+1,z+1),point(x+1,z)}};
		PangeaScriptTriangle b={.surface=PANGEA_SCRIPT_SURFACE_TERRAIN,.oneSided=true,.vertices={point(x,z),point(x,z+1),point(x+1,z+1)}};
		if (!visitor(&a,context) || !visitor(&b,context)) return false;
	}
	return true;
}

bool Sandbox_StaticBodies(void)
{
	for (int i=0;i<gSession.scene.boxCount;i++)
	{
		const PEBox* box=&gSession.scene.boxes[i];
		PangeaScriptObjectHandle handle;
		if (Sandbox_Spawn("box",(box->min.x+box->max.x)/2,(box->min.y+box->max.y)/2,(box->min.z+box->max.z)/2,&handle)!=PANGEA_SCRIPT_OK) return false;
		SandboxActor* actor=Sandbox_Actor(handle);
		if (!actor) return false;
		actor->halfExtents=(PEVector){(box->max.x-box->min.x)/2,(box->max.y-box->min.y)/2,(box->max.z-box->min.z)/2};
		actor->collision=true; actor->motion=2; actor->layer=box->layer; actor->color=(PEColor){.28f,.38f,.46f,1};
	}
	return true;
}
