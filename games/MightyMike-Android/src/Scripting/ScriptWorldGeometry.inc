static bool VisitTileEdge(PangeaScriptVector3 a, PangeaScriptVector3 b, float back, float front,
	PangeaScriptGeometryVisitor visitor, void* context)
{
	PangeaScriptTriangle triangle = {.surface = PANGEA_SCRIPT_SURFACE_TERRAIN, .oneSided = true};
	triangle.vertices[0] = (PangeaScriptVector3){a.x,a.y,back};
	triangle.vertices[1] = (PangeaScriptVector3){b.x,b.y,back};
	triangle.vertices[2] = (PangeaScriptVector3){b.x,b.y,front};
	if (!visitor(&triangle,context)) return false;
	triangle.vertices[1] = triangle.vertices[2];
	triangle.vertices[2] = (PangeaScriptVector3){a.x,a.y,front};
	return visitor(&triangle,context);
}

static bool VisitTileGeometry(const PangeaScriptBounds* bounds, PangeaScriptSurface surface,
	PangeaScriptGeometryVisitor visitor, void* context)
{
	if (surface == PANGEA_SCRIPT_SURFACE_FENCE) return false;
	if (!gPlayfield || !gTileAttributes || bounds->max.x < 0 || bounds->max.y < 0 || bounds->min.x >= gPlayfieldWidth || bounds->min.y >= gPlayfieldHeight) return true;
	// A tile's far edge still touches a query starting exactly on the next cell.
	int left = (int)fmax(0,ceil(bounds->min.x/TILE_SIZE)-1);
	int right = (int)fmin((gPlayfieldWidth-1)/TILE_SIZE,floor(bounds->max.x/TILE_SIZE));
	int top = (int)fmax(0,ceil(bounds->min.y/TILE_SIZE)-1);
	int bottom = (int)fmin((gPlayfieldHeight-1)/TILE_SIZE,floor(bounds->max.y/TILE_SIZE));
	if ((double)(right-left+1)*(bottom-top+1) > 16384) return false;
	for (int row = top; row <= bottom; row++)
	for (int col = left; col <= right; col++) {
		const TileAttribType* attributes = GetFullMapTileAttribs((uint16_t)(col*TILE_SIZE),(uint16_t)(row*TILE_SIZE));
		if (!attributes) continue;
		PangeaScriptVector3 a = {col*TILE_SIZE,row*TILE_SIZE,0}, b = {(col+1)*TILE_SIZE,(row+1)*TILE_SIZE,0};
		float back = bounds->min.z-1, front = bounds->max.z+1;
		unsigned bits = attributes->bits;
		if ((bits & TILE_ATTRIB_TOPSOLID) && !VisitTileEdge(a,(PangeaScriptVector3){b.x,a.y,0},back,front,visitor,context)) return false;
		if ((bits & TILE_ATTRIB_BOTTOMSOLID) && !VisitTileEdge(b,(PangeaScriptVector3){a.x,b.y,0},back,front,visitor,context)) return false;
		if ((bits & TILE_ATTRIB_LEFTSOLID) && !VisitTileEdge((PangeaScriptVector3){a.x,b.y,0},a,back,front,visitor,context)) return false;
		if ((bits & TILE_ATTRIB_RIGHTSOLID) && !VisitTileEdge((PangeaScriptVector3){b.x,a.y,0},b,back,front,visitor,context)) return false;
	}
	return true;
}
