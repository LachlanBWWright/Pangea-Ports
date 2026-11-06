#include "game.h"
#include <assert.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* Keep the production parser and recovery bridge; replace only disk, model
 * bookkeeping and GL boundaries so damaged assets run without a GPU. */

extern bool PangeaScript_LoadCustomBG3D(FSSpec*, int);
extern jmp_buf gPangeaScriptFatalJump;
extern bool gPangeaScriptFatalBoundaryActive;
SDL_GLContext gAGLContext;
static unsigned char bytes[2000000];
static unsigned char realFixture[sizeof(bytes)];
static size_t length, offset;
static unsigned allocations;
static bool fileOpen;

void DoFatalAlert(const char* format, ...)
{
	(void)format;
	assert(gPangeaScriptFatalBoundaryActive);
	longjmp(gPangeaScriptFatalJump, 1);
}

void* AllocPtr(long size)
{
	assert(size >= 0 && size < 16000000);
	void* value = calloc(1, size ? (size_t)size : 1);
	assert(value);
	allocations++;
	return value;
}

void SafeDisposePtr(void* value)
{
	if (!value) return;
	assert(allocations > 0);
	allocations--;
	free(value);
}

OSErr FSpOpenDF(const FSSpec* spec, char permission, short* ref)
{
	(void)spec; (void)permission;
	assert(!fileOpen);
	fileOpen = true;
	offset = 0;
	*ref = 1;
	return noErr;
}

OSErr FSClose(short ref) { (void)ref; assert(fileOpen); fileOpen = false; return noErr; }
OSErr FSRead(short ref, long* count, Ptr destination)
{
	(void)ref;
	size_t remaining = length - offset;
	size_t requested = (size_t)*count;
	if (requested > remaining) requested = remaining;
	memcpy(destination, bytes + offset, requested);
	offset += requested;
	bool truncated = requested != (size_t)*count;
	*count = (long)requested;
	return truncated ? eofErr : noErr;
}

MetaObjectPtr MO_CreateNewObjectOfType(uint32_t type, uint32_t subtype, const void* data)
{
	size_t size = type == MO_TYPE_GROUP ? sizeof(MOGroupObject)
		: type == MO_TYPE_MATERIAL ? sizeof(MOMaterialObject) : sizeof(MOVertexArrayObject);
	MetaObjectHeader* object = AllocPtr((long)size);
	object->type = type;
	object->subType = subtype;
	object->refCount = 1;
	if (type == MO_TYPE_MATERIAL) ((MOMaterialObject*)object)->objectData = *(const MOMaterialData*)data;
	if (type == MO_TYPE_GEOMETRY) ((MOVertexArrayObject*)object)->objectData = *(const MOVertexArrayData*)data;
	return object;
}

void MO_AppendToGroup(MOGroupObject* group, MetaObjectPtr value)
{
	MOGroupData* data = &group->objectData;
	if (data->numObjectsInGroup >= MO_MAX_ITEMS_IN_GROUP) DoFatalAlert("group overflow");
	data->groupContents[data->numObjectsInGroup++] = value;
	((MetaObjectHeader*)value)->refCount++;
}

void MO_DisposeObjectReference(MetaObjectPtr value)
{
	MetaObjectHeader* object = value;
	if (--object->refCount) return;
	if (object->type == MO_TYPE_GROUP)
	{
		MOGroupData* data = &((MOGroupObject*)value)->objectData;
		for (int i = 0; i < data->numObjectsInGroup; i++) MO_DisposeObjectReference(data->groupContents[i]);
	}
	if (object->type == MO_TYPE_MATERIAL)
	{
		MOMaterialData* data = &((MOMaterialObject*)value)->objectData;
		for (unsigned i = 0; i < data->numMipmaps; i++) SafeDisposePtr(data->texturePixels[i]);
	}
	if (object->type == MO_TYPE_GEOMETRY)
	{
		MOVertexArrayData* data = &((MOVertexArrayObject*)value)->objectData;
		SafeDisposePtr(data->points); SafeDisposePtr(data->normals);
		SafeDisposePtr(data->colorsByte); SafeDisposePtr(data->colorsFloat); SafeDisposePtr(data->triangles);
		for (int i = 0; i < MAX_MATERIAL_LAYERS; i++) SafeDisposePtr(data->uvs[i]);
	}
	SafeDisposePtr(value);
}

void MO_CalcBoundingBox(MetaObjectPtr value, OGLBoundingBox* box, OGLMatrix4x4* matrix)
{ (void)value; (void)matrix; memset(box, 0, sizeof(*box)); }
void MO_CalcBoundingSphere(MetaObjectPtr value, float* radius) { (void)value; *radius = 0; }
GLuint OGL_TextureMap_Load(void* image, int width, int height, GLint src, GLint dst, GLint type)
{ (void)image; (void)width; (void)height; (void)src; (void)dst; (void)type; return 1; }
Boolean LoadCustomSkeleton(Byte type, FSSpec* skeleton, FSSpec* model)
{ (void)type; (void)skeleton; (void)model; return false; }
void FreeSkeletonFile(Byte type) { (void)type; }

static void word(uint32_t value)
{
	assert(length + 4 <= sizeof(bytes));
	bytes[length++] = value >> 24; bytes[length++] = value >> 16;
	bytes[length++] = value >> 8; bytes[length++] = value;
}

static void header(void)
{
	memset(bytes, 0, sizeof(bytes));
	memcpy(bytes, "BG3D", 4);
	length = sizeof(BG3DHeaderType);
}

static void load(bool accepted)
{
	FSSpec spec = {0};
	int group = MODEL_GROUP_SCRIPT_CUSTOM_BASE;
	assert(PangeaScript_LoadCustomBG3D(&spec, group) == accepted);
	DisposeBG3DContainer(group);
	assert(allocations == 0);
	assert(!fileOpen);
	assert(!gPangeaScriptFatalBoundaryActive);
}

static void valid(void)
{
	header(); word(BG3D_TAGTYPE_GROUPSTART); word(BG3D_TAGTYPE_GROUPEND); word(BG3D_TAGTYPE_ENDFILE);
	load(true);
}

int main(int argc, char** argv)
{
	assert(argc == 2);
	InitBG3DManager();
	valid();
	for (size_t cut = 0; cut < sizeof(BG3DHeaderType) + 4; cut++)
	{
		header(); word(BG3D_TAGTYPE_ENDFILE); length = cut; load(false); valid();
	}
	for (unsigned tag = BG3D_TAGTYPE_VERTEXARRAY; tag <= BG3D_TAGTYPE_TRIANGLEARRAY; tag++)
	{
		header(); word(tag); load(false); valid();
	}
	const unsigned invalidTags[] = {BG3D_TAGTYPE_BOUNDINGBOX, BG3D_TAGTYPE_GROUPEND,
		BG3D_TAGTYPE_MATERIALDIFFUSECOLOR, BG3D_TAGTYPE_TEXTUREMAP, 0xffffffff};
	for (unsigned i = 0; i < sizeof(invalidTags) / sizeof(*invalidTags); i++)
	{
		header(); word(invalidTags[i]); load(false); valid();
	}
	header();
	for (unsigned i = 0; i <= MAX_BG3D_MATERIALS; i++) { word(BG3D_TAGTYPE_MATERIALFLAGS); word(0); }
	load(false); valid();
	header();
	for (unsigned i = 0; i < 51; i++) word(BG3D_TAGTYPE_GROUPSTART);
	load(false); valid();
	for (unsigned field = 0; field < 4; field++)
	{
		header(); word(BG3D_TAGTYPE_GEOMETRY);
		for (unsigned i = 0; i < sizeof(BG3DGeometryHeader) / 4; i++)
			word(i == (field == 0 ? 1 : field == 1 ? 7 : field == 2 ? 8 : 0)
				? (field == 0 ? MAX_MATERIAL_LAYERS + 1 : 0xffffffff) : 0);
		load(false); valid();
	}
	for (unsigned mode = 0; mode < 2; mode++)
	{
		header(); word(BG3D_TAGTYPE_GEOMETRY);
		for (unsigned i = 0; i < sizeof(BG3DGeometryHeader) / 4; i++)
			word(i == 1 ? (mode == 0 ? 0xfffffffe : 1) : 0);
		load(false); valid();
	}
	FILE* fixture = fopen(argv[1], "rb");
	assert(fixture);
	length = fread(bytes, 1, sizeof(bytes), fixture);
	assert(length > 10000 && length < sizeof(bytes));
	assert(fclose(fixture) == 0);
	load(true);
	size_t fixtureLength = length;
	memcpy(realFixture, bytes, length);
	for (unsigned sample = 0; sample < 64; sample++)
	{
		memcpy(bytes, realFixture, fixtureLength);
		length = fixtureLength * sample / 64;
		load(false);
		memcpy(bytes, realFixture, fixtureLength);
		length = fixtureLength;
		load(true);
	}
	uint32_t seed = 0x716ba53;
	for (unsigned sample = 0; sample < 64; sample++)
	{
		seed = seed * 1664525u + 1013904223u;
		header(); word(seed | 0x80000000u); load(false);
		memcpy(bytes, realFixture, fixtureLength);
		length = fixtureLength;
		load(true);
	}
	return 0;
}
