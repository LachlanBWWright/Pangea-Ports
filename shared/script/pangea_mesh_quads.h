#pragma once
#include "pangea_script.h"

static inline bool ScriptVisitQuad(const PangeaScriptVector3 points[4], bool backward, PangeaScriptSurface surface,
	PangeaScriptGeometryVisitor visitor, void* context)
{
	const int backwardTriangles[2][3] = {{0,1,2},{0,2,3}};
	const int forwardTriangles[2][3] = {{0,1,3},{1,2,3}};
	const int (*indices)[3] = backward ? backwardTriangles : forwardTriangles;
	for (int i = 0; i < 2; i++) {
		PangeaScriptTriangle triangle = {.surface = surface};
		for (int j = 0; j < 3; j++) triangle.vertices[j] = points[indices[i][j]];
		if (!visitor(&triangle,context)) return false;
	}
	return true;
}
