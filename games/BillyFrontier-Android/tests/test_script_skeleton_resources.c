#define FSpOpenResFile CorpusOpenResFile
#define UseResFile CorpusUseResFile
#define ResError CorpusResError
#define CloseResFile CorpusCloseResFile
#define ReleaseResource CorpusReleaseResource
#define GetResource CorpusGetResource
#include "../Source/System/File.c"
#define LoadBonesReferenceModel CorpusUnusedReferenceModel
#include "../Source/Skeleton/Bones.c"
#undef LoadBonesReferenceModel
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct { ResType type; short id; unsigned char* bytes; size_t size; size_t limit; } Resource;
static Resource resources[4096];
static size_t resourceCount;
static void* allocations[512];
static size_t allocationCount;
static int opens, closes;

void DoFatalAlert(const char* format, ...)
{
	va_list args;
	va_start(args, format);
	vfprintf(stderr, format, args);
	va_end(args);
	abort();
}

void* AllocPtr(long size)
{
	assert(size >= 0 && allocationCount < 512);
	void* pointer = calloc(1, size ? (size_t)size : 1);
	assert(pointer);
	allocations[allocationCount++] = pointer;
	return pointer;
}

short FSpOpenResFile(const FSSpec* spec, char permission) { (void)spec; (void)permission; opens++; return 1; }
void UseResFile(short ref) { assert(ref == 1); }
OSErr ResError(void) { return 0; }
void CloseResFile(short ref) { assert(ref == 1); closes++; }
void ReleaseResource(Handle resource) { DisposeHandle(resource); }

Handle GetResource(ResType type, short id)
{
	for (size_t i = 0; i < resourceCount; i++)
	{
		Resource* resource = &resources[i];
		if (resource->type != type || resource->id != id) continue;
		if (resource->limit == SIZE_MAX) return NULL;
		Handle handle = NewHandle((Size)resource->limit);
		assert(handle);
		memcpy(*handle, resource->bytes, resource->limit);
		return handle;
	}
	return NULL;
}

void AllocSkeletonDefinitionMemory(SkeletonDefType* skeleton)
{
	skeleton->NumAnimEvents = AllocPtr(skeleton->NumAnims);
	Alloc_2d_array(AnimEventType, skeleton->AnimEventsList, skeleton->NumAnims, MAX_ANIM_EVENTS);
	skeleton->Bones = AllocPtr(sizeof(BoneDefinitionType) * skeleton->NumBones);
	skeleton->decomposedPointList = AllocPtr(sizeof(DecomposedPointType) * MAX_DECOMPOSED_POINTS);
	skeleton->decomposedNormalsList = AllocPtr(sizeof(OGLVector3D) * MAX_DECOMPOSED_NORMALS);
}

void LoadBonesReferenceModel(FSSpec* spec, SkeletonDefType* skeleton, int type)
{
	(void)spec; (void)type;
	Handle points = GetResource('RelP', 1000);
	assert(points);
	skeleton->numDecomposedPoints = GetHandleSize(points) / sizeof(OGLPoint3D);
	ReleaseResource(points);
}

static void ReadCorpus(const char* path)
{
	FILE* file = fopen(path, "rb");
	assert(file);
	assert(!fseek(file, 0, SEEK_END));
	long size = ftell(file);
	assert(size > 64 && !fseek(file, 0, SEEK_SET));
	unsigned char* bytes = malloc(size);
	assert(bytes && fread(bytes, 1, size, file) == (size_t)size);
	fclose(file);
	size_t fork = 0;
	for (int entry = 0; entry < UnpackU16BE(bytes + 24); entry++)
	{
		unsigned char* descriptor = bytes + 26 + entry * 12;
		if (UnpackU32BE(descriptor) == 2) fork = UnpackU32BE(descriptor + 4);
	}
	assert(fork && fork + 16 < (size_t)size);
	size_t data = fork + UnpackU32BE(bytes + fork);
	size_t map = fork + UnpackU32BE(bytes + fork + 4);
	size_t types = map + UnpackU16BE(bytes + map + 24);
	for (int type = 0; type <= UnpackU16BE(bytes + types); type++)
	{
		unsigned char* descriptor = bytes + types + 2 + type * 8;
		size_t refs = types + UnpackU16BE(descriptor + 6);
		for (int ref = 0; ref <= UnpackU16BE(descriptor + 4); ref++)
		{
			unsigned char* record = bytes + refs + ref * 12;
			size_t offset = data + (UnpackU32BE(record + 4) & 0xffffff);
			size_t length = UnpackU32BE(bytes + offset);
			assert(resourceCount < 4096 && offset + 4 + length <= (size_t)size);
			Resource* resource = &resources[resourceCount++];
			resource->type = UnpackU32BE(descriptor);
			resource->id = (short)UnpackU16BE(record);
			resource->size = resource->limit = length;
			resource->bytes = malloc(length ? length : 1);
			assert(resource->bytes);
			memcpy(resource->bytes, bytes + offset + 4, length);
		}
	}
	free(bytes);
}

static void Load(bool valid)
{
	FSSpec spec = {0};
	SkeletonDefType* skeleton = LoadSkeletonFileFromSpecs(SKELETON_TYPE_SCRIPT_CUSTOM_BASE, &spec, &spec);
	assert((skeleton != NULL) == valid);
	assert(opens == closes);
	if (!valid) assert(allocationCount == 0);
	for (size_t i = 0; i < allocationCount; i++) free(allocations[i]);
	allocationCount = 0;
}

static void RejectField(Resource* resource, size_t offset, size_t length)
{
	unsigned char previous[4];
	assert(length <= sizeof(previous) && offset + length <= resource->size);
	memcpy(previous, resource->bytes + offset, length);
	memset(resource->bytes + offset, 0xff, length);
	resource->bytes[offset] = 0x7f;
	Load(false);
	memcpy(resource->bytes + offset, previous, length);
	Load(true);
}

int main(int argc, char** argv)
{
	assert(argc == 2);
	ReadCorpus(argv[1]);
	Load(true);
	size_t cases = 0;
	for (size_t i = 0; i < resourceCount; i++)
	{
		Resource* resource = &resources[i];
		if (resource->type != 'Hedr' && resource->type != 'Bone' && resource->type != 'BonP' && resource->type != 'BonN' && resource->type != 'RelP' && resource->type != 'AnHd' && resource->type != 'Evnt' && resource->type != 'NumK' && resource->type != 'KeyF') continue;
		resource->limit = SIZE_MAX;
		Load(false);
		resource->limit = resource->size;
		Load(true);
		resource->limit = 0;
		/* Empty event/keyframe/index arrays can be valid when their count is zero. */
		if (resource->size) { Load(false); cases++; }
		resource->limit = resource->size;
		Load(true);
		cases++;
		if (resource->type == 'Hedr')
		{
			for (size_t field = 0; field < 6; field += 2) RejectField(resource, field, 2);
			cases += 3;
		}
		if (resource->type == 'Bone')
		{
			RejectField(resource, 0, 2);
			RejectField(resource, offsetof(File_BoneDefinitionType, numPointsAttachedToBone), 2);
			RejectField(resource, offsetof(File_BoneDefinitionType, numNormalsAttachedToBone), 2);
			cases += 3;
		}
		if (resource->type == 'AnHd') { RejectField(resource, offsetof(SkeletonFile_AnimHeader_Type, numAnimEvents), 2); cases++; }
		if ((resource->type == 'BonP' || resource->type == 'BonN') && resource->size >= 2) { RejectField(resource, 0, 2); cases++; }
		if (resource->type == 'NumK')
		{
			for (size_t joint = 0; joint < resource->size; joint++) RejectField(resource, joint, 1);
			cases += resource->size;
		}
	}
	printf("Skeleton resource corpus: %zu rejection/recovery cases\n", cases);
	for (size_t i = 0; i < resourceCount; i++) free(resources[i].bytes);
	return 0;
}
