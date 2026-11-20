#include "pangea_script.h"
#include "pangea_script_native_cost.h"

#include <float.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

static bool finite_vector(const PangeaScriptVector3* vector)
{
	return vector && isfinite(vector->x) && isfinite(vector->y) && isfinite(vector->z);
}

static bool valid_bounds(const PangeaScriptBounds* bounds)
{
	return bounds && finite_vector(&bounds->min) && finite_vector(&bounds->max) &&
		bounds->min.x <= bounds->max.x && bounds->min.y <= bounds->max.y && bounds->min.z <= bounds->max.z;
}

static bool matching_handle(PangeaScriptObjectHandle a, PangeaScriptObjectHandle b)
{
	return a.id == b.id && a.generation == b.generation;
}

static bool intersect_bounds(const PangeaScriptVector3* origin, const PangeaScriptVector3* delta,
	const PangeaScriptBounds* bounds, bool sweep, float* fraction, PangeaScriptVector3* normal)
{
	const float start[] = {origin->x, origin->y, origin->z};
	const float movement[] = {delta->x, delta->y, delta->z};
	const float minimum[] = {bounds->min.x, bounds->min.y, bounds->min.z};
	const float maximum[] = {bounds->max.x, bounds->max.y, bounds->max.z};
	double entry = -INFINITY, exit = INFINITY;
	int entryAxis = -1, dominantAxis = -1;
	float entrySign = 0, dominantMovement = 0;
	for (int axis = 0; axis < 3; axis++)
	{
		if (fabsf(movement[axis]) > dominantMovement)
		{
			dominantAxis = axis; dominantMovement = fabsf(movement[axis]);
		}
		if (movement[axis] == 0)
		{
			if (start[axis] < minimum[axis] || start[axis] > maximum[axis]) return false;
			// Tangential box movement must slide; a zero-depth axis still permits 2D collision queries.
			if (sweep && maximum[axis] > minimum[axis] && (start[axis] == minimum[axis] || start[axis] == maximum[axis])) return false;
			continue;
		}
		double first = ((double)minimum[axis]-start[axis])/movement[axis];
		double last = ((double)maximum[axis]-start[axis])/movement[axis];
		float sign = -1;
		if (first > last) { double swapped = first; first = last; last = swapped; sign = 1; }
		if (first > entry) { entry = first; entryAxis = axis; entrySign = sign; }
		if (last < exit) exit = last;
		if (entry > exit) return false;
	}
	if (dominantAxis < 0 || entry > 1 || exit < 0 || (sweep && exit <= 0 && entry < 0)) return false;
	*normal = (PangeaScriptVector3){0};
	float components[3] = {0};
	if (entry < 0)
	{
		*fraction = 0;
		components[dominantAxis] = movement[dominantAxis] > 0 ? -1 : 1;
	}
	else
	{
		*fraction = (float)entry;
		components[entryAxis] = entrySign;
	}
	normal->x = components[0]; normal->y = components[1]; normal->z = components[2];
	return true;
}

typedef struct GeometryQuery
{
	const PangeaScriptVector3 *origin, *delta, *halfSize;
	PangeaScriptCollisionHit* output;
	unsigned triangles;
	PangeaScriptStatus status;
} GeometryQuery;

static bool visit_triangle(const PangeaScriptTriangle* triangle, void* context)
{
	GeometryQuery* query = context;
	if (++query->triangles > 131072) { query->status=PANGEA_SCRIPT_BUDGET_EXCEEDED; return false; }
	if (!triangle || triangle->surface < PANGEA_SCRIPT_SURFACE_TERRAIN || triangle->surface > PANGEA_SCRIPT_SURFACE_FENCE) { query->status=PANGEA_SCRIPT_RUNTIME_ERROR; return false; }
	for (int i = 0; i < 3; i++) if (!finite_vector(&triangle->vertices[i])) { query->status=PANGEA_SCRIPT_RUNTIME_ERROR; return false; }
	PangeaScriptCollisionHit hit;
	if (PangeaScript_IntersectTriangle(query->origin,query->delta,query->halfSize,triangle,&hit) &&
		(!query->output->surface || hit.fraction < query->output->fraction)) *query->output = hit;
	return true;
}

static PangeaScriptStatus query_objects(const PangeaScriptBounds* broadphase, const PangeaScriptVector3* origin,
	const PangeaScriptVector3* delta, const PangeaScriptVector3* halfSize, const char* category,
	PangeaScriptObjectHandle ignore, PangeaScriptCollisionHit* output)
{
	PangeaScriptObjectHandle objects[PANGEA_SCRIPT_OBJECT_CAPACITY + 1];
	int count = 0;
	if (!valid_bounds(broadphase)) return PANGEA_SCRIPT_BAD_ARGUMENT;
	PangeaScriptStatus status=PangeaScript_OverlapBoxResult(broadphase,category,objects,PANGEA_SCRIPT_OBJECT_CAPACITY+1,&count);
	if (status!=PANGEA_SCRIPT_OK) return status;
	if (count>PANGEA_SCRIPT_OBJECT_CAPACITY) return PANGEA_SCRIPT_BUDGET_EXCEEDED;
	*output = (PangeaScriptCollisionHit){0};
	float nearest = FLT_MAX;
	const PangeaScriptGameplayOps* gameplay = PangeaScript_GetGameplayOps();
	for (int i = 0; i < count; i++)
	{
		if (matching_handle(objects[i], ignore)) continue;
		if (gameplay && gameplay->usesObjectGeometry && gameplay->usesObjectGeometry(objects[i]))
		{
			if (!gameplay->queryObjectGeometry) return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
			PangeaScriptCollisionHit hit={0};
			status=gameplay->queryObjectGeometry(objects[i],broadphase,origin,delta,halfSize,&hit);
			if (status!=PANGEA_SCRIPT_OK) return status;
			if (hit.surface && hit.fraction<nearest) { nearest=hit.fraction; *output=hit; }
			continue;
		}
		PangeaScriptBounds bounds;
		if (!PangeaScript_GetObjectBounds(objects[i], &bounds) || !valid_bounds(&bounds)) return PANGEA_SCRIPT_RUNTIME_ERROR;
		if (halfSize)
		{
			bounds.min.x -= halfSize->x; bounds.max.x += halfSize->x;
			bounds.min.y -= halfSize->y; bounds.max.y += halfSize->y;
			bounds.min.z -= halfSize->z; bounds.max.z += halfSize->z;
			if (!valid_bounds(&bounds)) return PANGEA_SCRIPT_BAD_ARGUMENT;
		}
		float fraction;
		PangeaScriptVector3 normal;
		if (!intersect_bounds(origin,delta,&bounds,halfSize != NULL,&fraction,&normal) || fraction >= nearest) continue;
		nearest = fraction;
		*output = (PangeaScriptCollisionHit){.surface = PANGEA_SCRIPT_SURFACE_OBJECT, .object = objects[i], .fraction = fraction, .normal = normal,
			.position = {origin->x+delta->x*fraction, origin->y+delta->y*fraction, origin->z+delta->z*fraction}};
		if (!finite_vector(&output->position)) return PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	return PANGEA_SCRIPT_OK;
}

static PangeaScriptStatus query_geometry(const PangeaScriptBounds* broadphase, const PangeaScriptVector3* origin,
	const PangeaScriptVector3* delta, const PangeaScriptVector3* halfSize, const char* category,
	PangeaScriptObjectHandle ignore, PangeaScriptCollisionHit* output)
{
	*output = (PangeaScriptCollisionHit){0};
	bool terrain = !strcmp(category,"terrain"), fence = !strcmp(category,"fence");
	if (!valid_bounds(broadphase)) return PANGEA_SCRIPT_BAD_ARGUMENT;
	bool world = !strcmp(category,"world") || !strcmp(category,"solid");
	if (!terrain && !fence)
	{
		PangeaScriptStatus status=query_objects(broadphase,origin,delta,halfSize,world ? "solid" : category,ignore,output);
		if (status!=PANGEA_SCRIPT_OK) return status;
	}
	const PangeaScriptGameplayOps* gameplay = PangeaScript_GetGameplayOps();
	if (!(terrain || fence || world)) return PANGEA_SCRIPT_OK;
	if (!gameplay || !gameplay->visitGeometry) return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	PangeaScriptSurface surface = terrain ? PANGEA_SCRIPT_SURFACE_TERRAIN : fence ? PANGEA_SCRIPT_SURFACE_FENCE : PANGEA_SCRIPT_SURFACE_NONE;
	if (surface && !(gameplay->geometrySurfaces & (1u << surface))) return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	GeometryQuery query = {origin,delta,halfSize,output,0,PANGEA_SCRIPT_OK};
	PangeaNativeMeasurement cost = PangeaScript_BeginNativeCost(PANGEA_NATIVE_GEOMETRY);
	bool complete=gameplay->visitGeometry(broadphase,surface,visit_triangle,&query);
	PangeaNativeCosts_End(cost);
	if (query.status!=PANGEA_SCRIPT_OK) return query.status;
	return complete ? PANGEA_SCRIPT_OK : PANGEA_SCRIPT_RUNTIME_ERROR;
}

bool PangeaScript_IntersectBoundsSegment(const PangeaScriptBounds* bounds, const PangeaScriptVector3* from,
	const PangeaScriptVector3* to, PangeaScriptCollisionHit* output)
{
	if (!valid_bounds(bounds) || !finite_vector(from) || !finite_vector(to) || !output) return false;
	PangeaScriptVector3 delta={to->x-from->x,to->y-from->y,to->z-from->z},normal;
	float fraction;
	if (!finite_vector(&delta) || !intersect_bounds(from,&delta,bounds,false,&fraction,&normal)) return false;
	*output=(PangeaScriptCollisionHit){.surface=PANGEA_SCRIPT_SURFACE_OBJECT,.fraction=fraction,.normal=normal,
		.position={from->x+delta.x*fraction,from->y+delta.y*fraction,from->z+delta.z*fraction}};
	return true;
}

PangeaScriptStatus PangeaScript_RaycastResult(const PangeaScriptVector3* from, const PangeaScriptVector3* to,
	const char* category, PangeaScriptObjectHandle ignore, PangeaScriptCollisionHit* output)
{
	if (output) *output=(PangeaScriptCollisionHit){0};
	if (!finite_vector(from) || !finite_vector(to) || !category || !output) return PANGEA_SCRIPT_BAD_ARGUMENT;
	*output = (PangeaScriptCollisionHit){0};
	PangeaScriptVector3 delta = {to->x-from->x, to->y-from->y, to->z-from->z};
	if (!finite_vector(&delta)) return PANGEA_SCRIPT_BAD_ARGUMENT;
	PangeaScriptBounds bounds = {.min = {fminf(from->x,to->x),fminf(from->y,to->y),fminf(from->z,to->z)},
		.max = {fmaxf(from->x,to->x),fmaxf(from->y,to->y),fmaxf(from->z,to->z)}};
	PangeaScriptStatus status=query_geometry(&bounds,from,&delta,NULL,category,ignore,output);
	if (status!=PANGEA_SCRIPT_OK) *output=(PangeaScriptCollisionHit){0};
	return status;
}

bool PangeaScript_Raycast(const PangeaScriptVector3* from, const PangeaScriptVector3* to,
	const char* category, PangeaScriptObjectHandle ignore, PangeaScriptCollisionHit* output)
{
	return PangeaScript_RaycastResult(from,to,category,ignore,output)==PANGEA_SCRIPT_OK;
}

PangeaScriptStatus PangeaScript_SweepBoxResult(const PangeaScriptBounds* bounds, const PangeaScriptVector3* delta,
	const char* category, PangeaScriptObjectHandle ignore, PangeaScriptCollisionHit* output)
{
	if (output) *output=(PangeaScriptCollisionHit){0};
	if (!valid_bounds(bounds) || !finite_vector(delta) || !category || !output) return PANGEA_SCRIPT_BAD_ARGUMENT;
	*output = (PangeaScriptCollisionHit){0};
	PangeaScriptVector3 center = {bounds->min.x*.5f+bounds->max.x*.5f,bounds->min.y*.5f+bounds->max.y*.5f,bounds->min.z*.5f+bounds->max.z*.5f};
	PangeaScriptVector3 half = {bounds->max.x*.5f-bounds->min.x*.5f,bounds->max.y*.5f-bounds->min.y*.5f,bounds->max.z*.5f-bounds->min.z*.5f};
	PangeaScriptBounds broadphase = {.min = {bounds->min.x+fminf(0,delta->x),bounds->min.y+fminf(0,delta->y),bounds->min.z+fminf(0,delta->z)},
		.max = {bounds->max.x+fmaxf(0,delta->x),bounds->max.y+fmaxf(0,delta->y),bounds->max.z+fmaxf(0,delta->z)}};
	PangeaScriptStatus status=query_geometry(&broadphase,&center,delta,&half,category,ignore,output);
	if (status!=PANGEA_SCRIPT_OK) *output=(PangeaScriptCollisionHit){0};
	return status;
}

bool PangeaScript_SweepBox(const PangeaScriptBounds* bounds, const PangeaScriptVector3* delta,
	const char* category, PangeaScriptObjectHandle ignore, PangeaScriptCollisionHit* output)
{
	return PangeaScript_SweepBoxResult(bounds,delta,category,ignore,output)==PANGEA_SCRIPT_OK;
}
