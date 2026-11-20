#include "mesh_collision.h"
#include "attachments.h"
#include <math.h>

static bool live_model(const SandboxActor* actor)
{
	return actor && actor->active && actor->model>=0 && actor->model<gWorld.modelCount &&
		actor->collisionModelVersion==gWorld.modelVersions[actor->model] && gWorld.models[actor->model].meshCount;
}

static unsigned triangles(const SandboxActor* actor)
{
	if (!actor || actor->model<0 || actor->model>=gWorld.modelCount) return 0;
	const PEModel* model=&gWorld.models[actor->model];
	unsigned count=0;
	for (int i=0;i<model->meshCount;i++)
		if (model->meshes[i].group==actor->group) count+=model->meshes[i].indexCount/3;
	return count;
}

bool Sandbox_MeshColliderConfigure(SandboxActor* actor,bool enabled)
{
	if (!actor || !actor->active) return false;
	if (!enabled) { actor->meshCollision=false; actor->collisionModelVersion=0; return true; }
	unsigned count=triangles(actor);
	if (!count || count>SANDBOX_COLLISION_TRIANGLES) return false;
	for (int i=0;i<SANDBOX_ACTORS;i++)
	{
		const SandboxActor* other=&gWorld.actors[i];
		if (other!=actor && other->meshCollision && live_model(other)) count+=triangles(other);
		if (count>SANDBOX_COLLISION_TRIANGLES) return false;
	}
	actor->meshCollision=true;
	actor->collisionModelVersion=gWorld.modelVersions[actor->model];
	actor->collision=true;
	actor->motion=2;
	actor->gravity=0;
	actor->velocity=(PEVector){0};
	return true;
}

bool Sandbox_UsesMeshGeometry(PangeaScriptObjectHandle handle)
{
	const SandboxActor* actor=Sandbox_Actor(handle);
	// Keep stale mesh instances out of the AABB fallback after an asset generation changes.
	return actor && actor->meshCollision;
}

typedef struct MeshTransform { float matrix[16]; } MeshTransform;

static MeshTransform transform_for(const SandboxActor* a)
{
	MeshTransform out;
	Sandbox_ActorWorldMatrix(a,out.matrix);
	return out;
}

static PangeaScriptVector3 transform(const MeshTransform* t,PEVector p)
{
	const float* m=t->matrix;
	return (PangeaScriptVector3){m[0]*p.x+m[4]*p.y+m[8]*p.z+m[12],
		m[1]*p.x+m[5]*p.y+m[9]*p.z+m[13],m[2]*p.x+m[6]*p.y+m[10]*p.z+m[14]};
}

static bool overlaps(const PangeaScriptTriangle* triangle,const PangeaScriptBounds* bounds)
{
	float minX=triangle->vertices[0].x,maxX=minX,minY=triangle->vertices[0].y,maxY=minY;
	float minZ=triangle->vertices[0].z,maxZ=minZ;
	for (int i=1;i<3;i++)
	{
		PangeaScriptVector3 p=triangle->vertices[i];
		minX=fminf(minX,p.x); maxX=fmaxf(maxX,p.x); minY=fminf(minY,p.y); maxY=fmaxf(maxY,p.y);
		minZ=fminf(minZ,p.z); maxZ=fmaxf(maxZ,p.z);
	}
	return minX<=bounds->max.x && maxX>=bounds->min.x && minY<=bounds->max.y && maxY>=bounds->min.y &&
		minZ<=bounds->max.z && maxZ>=bounds->min.z;
}

PangeaScriptStatus Sandbox_MeshTriangles(PangeaScriptObjectHandle handle,const PangeaScriptBounds* broadphase,
	PangeaScriptGeometryVisitor visitor,void* context)
{
	if (!visitor || !broadphase) return PANGEA_SCRIPT_BAD_ARGUMENT;
	const SandboxActor* actor=Sandbox_Actor(handle);
	if (!actor || !actor->meshCollision || !live_model(actor)) return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (!actor->enabled || !actor->collision) return PANGEA_SCRIPT_OK;
	const PEModel* model=&gWorld.models[actor->model];
	MeshTransform matrix=transform_for(actor);
	unsigned visited=0;
	for (int i=0;i<model->meshCount;i++)
	{
		const PEMesh* mesh=&model->meshes[i];
		if (mesh->group!=actor->group) continue;
		for (uint32_t j=0;j+2<mesh->indexCount;j+=3)
		{
			if (++visited>SANDBOX_COLLISION_TRIANGLES) return PANGEA_SCRIPT_BUDGET_EXCEEDED;
			PangeaScriptTriangle triangle={.surface=PANGEA_SCRIPT_SURFACE_OBJECT,.oneSided=false};
			for (int v=0;v<3;v++)
			{
				if (mesh->indices[j+v]>=mesh->vertexCount) return PANGEA_SCRIPT_RUNTIME_ERROR;
				triangle.vertices[v]=transform(&matrix,mesh->vertices[mesh->indices[j+v]].position);
			}
			if (!overlaps(&triangle,broadphase)) continue;
			if (!visitor(&triangle,context)) return PANGEA_SCRIPT_BUDGET_EXCEEDED;
		}
	}
	return PANGEA_SCRIPT_OK;
}

typedef struct
{
	const PangeaScriptVector3* origin;
	const PangeaScriptVector3* delta;
	const PangeaScriptVector3* halfSize;
	PangeaScriptCollisionHit* output;
	PangeaScriptObjectHandle handle;
} MeshSweep;
static bool sweep_triangle(const PangeaScriptTriangle* triangle,void* context)
{
	MeshSweep* sweep=context; PangeaScriptCollisionHit hit={0};
	if (!PangeaScript_IntersectTriangle(sweep->origin,sweep->delta,sweep->halfSize,triangle,&hit)) return true;
	if (sweep->output->surface && sweep->output->fraction<=hit.fraction) return true;
	*sweep->output=hit; sweep->output->object=sweep->handle; return true;
}
PangeaScriptStatus Sandbox_MeshQuery(PangeaScriptObjectHandle handle,const PangeaScriptBounds* broadphase,
	const PangeaScriptVector3* origin,const PangeaScriptVector3* delta,const PangeaScriptVector3* halfSize,
	PangeaScriptCollisionHit* output)
{
	if (!output || !broadphase || !origin || !delta) return PANGEA_SCRIPT_BAD_ARGUMENT;
	*output=(PangeaScriptCollisionHit){0};
	MeshSweep sweep={origin,delta,halfSize,output,handle};
	return Sandbox_MeshTriangles(handle,broadphase,sweep_triangle,&sweep);
}
