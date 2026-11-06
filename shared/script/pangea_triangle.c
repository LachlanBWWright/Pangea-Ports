#include "pangea_script.h"
#include <math.h>

static bool finite_triangle_vector(const PangeaScriptVector3* value)
{
	return value && isfinite(value->x) && isfinite(value->y) && isfinite(value->z);
}

static PangeaScriptVector3 subtract(PangeaScriptVector3 a, PangeaScriptVector3 b)
{
	return (PangeaScriptVector3){a.x-b.x, a.y-b.y, a.z-b.z};
}
static PangeaScriptVector3 cross(PangeaScriptVector3 a, PangeaScriptVector3 b)
{
	return (PangeaScriptVector3){a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
static double dot(PangeaScriptVector3 a, PangeaScriptVector3 b)
{
	return (double)a.x*b.x + (double)a.y*b.y + (double)a.z*b.z;
}

typedef struct TriangleInterval
{
	double enter, exit;
	PangeaScriptVector3 normal;
} TriangleInterval;

static bool intersect_axis(PangeaScriptVector3 axis, const PangeaScriptVector3* origin,
	const PangeaScriptVector3* delta, const PangeaScriptVector3* half,
	const PangeaScriptTriangle* triangle, TriangleInterval* interval)
{
	if (!finite_triangle_vector(&axis)) return false;
	double length = sqrt(dot(axis, axis));
	if (length < 1e-10) return true;
	axis.x /= length; axis.y /= length; axis.z /= length;
	double minimum = dot(triangle->vertices[0], axis), maximum = minimum;
	for (int i = 1; i < 3; i++) {
		double projected = dot(triangle->vertices[i], axis);
		minimum = fmin(minimum, projected); maximum = fmax(maximum, projected);
	}
	double radius = fabs(axis.x)*half->x + fabs(axis.y)*half->y + fabs(axis.z)*half->z;
	double center = dot(*origin, axis), movement = dot(*delta, axis);
	if (fabs(movement) < 1e-12) {
		if (radius > 0 && minimum == maximum && (fabs(center+radius-minimum) < 1e-7 || fabs(center-radius-maximum) < 1e-7)) return false;
		return center + radius >= minimum && center - radius <= maximum;
	}
	double first = (minimum-radius-center)/movement, last = (maximum+radius-center)/movement;
	double sign = -1;
	if (first > last) { double swapped = first; first = last; last = swapped; sign = 1; }
	if (first > interval->enter) {
		interval->enter = first;
		interval->normal = (PangeaScriptVector3){axis.x*sign, axis.y*sign, axis.z*sign};
	}
	interval->exit = fmin(interval->exit, last);
	return interval->enter <= interval->exit;
}

bool PangeaScript_IntersectTriangle(const PangeaScriptVector3* origin, const PangeaScriptVector3* delta,
	const PangeaScriptVector3* halfSize, const PangeaScriptTriangle* triangle, PangeaScriptCollisionHit* output)
{
	if (!finite_triangle_vector(origin) || !finite_triangle_vector(delta) || !triangle || !output) return false;
	if (halfSize && (!finite_triangle_vector(halfSize) || halfSize->x < 0 || halfSize->y < 0 || halfSize->z < 0)) return false;
	for (int i = 0; i < 3; i++) if (!finite_triangle_vector(&triangle->vertices[i])) return false;
	const PangeaScriptVector3 axes[3] = {{1,0,0},{0,1,0},{0,0,1}};
	PangeaScriptVector3 half = halfSize ? *halfSize : (PangeaScriptVector3){0};
	PangeaScriptVector3 edges[3] = {subtract(triangle->vertices[1], triangle->vertices[0]),
		subtract(triangle->vertices[2], triangle->vertices[1]), subtract(triangle->vertices[0], triangle->vertices[2])};
	PangeaScriptVector3 normal = cross(edges[0], edges[1]);
	if (!finite_triangle_vector(&normal)) return false;
	if (dot(normal,normal) < 1e-16) return false;
	if (triangle->oneSided && dot(normal,*delta) >= 0) return false;
	TriangleInterval interval = {-INFINITY, 1, {0}};
	if (!intersect_axis(normal,origin,delta,&half,triangle,&interval)) return false;
	for (int i = 0; i < 3; i++) {
		if (!intersect_axis(axes[i],origin,delta,&half,triangle,&interval)) return false;
		for (int j = 0; j < 3; j++)
			if (!intersect_axis(cross(edges[j],axes[i]),origin,delta,&half,triangle,&interval)) return false;
	}
	if (interval.enter > 1 || interval.exit < 0 || (halfSize && interval.exit <= 0 && interval.enter < 0)) return false;
	if (interval.enter < 0) {
		double length = sqrt(dot(normal,normal));
		double facing = dot(normal,*delta) > 0 ? -1 : 1;
		interval.normal = (PangeaScriptVector3){normal.x/length*facing,normal.y/length*facing,normal.z/length*facing};
	}
	float fraction = (float)fmax(0,interval.enter);
	*output = (PangeaScriptCollisionHit){.surface = triangle->surface, .fraction = fraction, .normal = interval.normal,
		.position = {origin->x+delta->x*fraction,origin->y+delta->y*fraction,origin->z+delta->z*fraction}};
	return true;
}
