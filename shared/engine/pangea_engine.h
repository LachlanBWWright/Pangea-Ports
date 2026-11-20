#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { float x,y,z; } PEVector;
typedef struct { float r,g,b,a; } PEColor;
typedef struct { PEVector position,normal; float u,v; PEColor color; float extraUV[3][2]; } PEVertex;
typedef struct
{
	PEVertex* vertices;
	uint32_t* indices;
	uint32_t vertexCount,indexCount;
	int material,group;
	unsigned int layerCount,uvCount;
	int materials[4];
} PEMesh;
typedef struct
{
	PEColor color;
	unsigned char* rgba;
	unsigned int width,height,flags;
	float offsetU,offsetV,scaleU,scaleV,rotationUV,alphaCutoff;
	unsigned int renderFlags,blend;
} PEMaterial;
typedef struct { PEVector min,max; bool present; } PEModelGroup;
typedef struct
{
	PEMesh* meshes;
	PEMaterial* materials;
	PEModelGroup* groups;
	int meshCount,materialCount;
	size_t allocatedBytes;
	PEVector min,max;
	bool hasBounds;
} PEModel;

enum { PE_MAX_MESHES=512, PE_MAX_MATERIALS=512, PE_MAX_ASSET_BYTES=64*1024*1024 };
enum { PE_MATERIAL_BLEND=1<<1, PE_MATERIAL_CLAMP_U=1<<2, PE_MATERIAL_CLAMP_V=1<<3 };
enum { PE_RENDER_NO_DEPTH_WRITE=1, PE_RENDER_NO_DEPTH_TEST=2, PE_RENDER_CULL_BACK=4, PE_RENDER_UNLIT=8, PE_RENDER_UV_SCALE=16, PE_RENDER_ENV_SPHERE=32 };
enum { PE_BLEND_ALPHA, PE_BLEND_ADD, PE_BLEND_MULTIPLY, PE_BLEND_OPAQUE };
bool PEModel_LoadTexture(PEModel* model,int material,const char* path,char* error,size_t capacity);
bool PEModel_DecodeTexture(PEModel* model,int material,const unsigned char* bytes,size_t length,char* error,size_t capacity);

bool PEAssets_Init(char* error,size_t capacity);
void PEAssets_Shutdown(void);
bool PEAssets_PathAllowed(const char* path,const char* approved);
bool PEAssets_ResourcePathAllowed(const char* path,const char* approved);
bool PEAssets_ResourcePathAllowedInRoot(const char* path,const char* root);
bool PEAssets_SetRoot(const char* path,char* error,size_t capacity);
bool PEAssets_GetRoot(char* path,size_t capacity);
bool PEAssets_PrepareEntry(const char* entry,char* local,size_t localCapacity,char* asset,size_t assetCapacity,char* error,size_t capacity);

bool PEModel_Init(PEModel* model);
void PEModel_Dispose(PEModel* model);
void* PEModel_Allocate(PEModel* model,size_t count,size_t size);
PEMesh* PEModel_AddMesh(PEModel* model,uint32_t vertices,uint32_t triangles);
bool PEModel_Validate(PEModel* model);
bool PEModel_GroupBounds(const PEModel* model,int group,PEVector* min,PEVector* max);
bool PEModel_DecodeBG3D(const unsigned char* bytes,size_t size,PEModel* output,char* error,size_t capacity);
bool PEModel_Load3DMF(const char* path,PEModel* output,char* error,size_t capacity);
bool PEResource_Inspect(const char* path,int* types,int* resources,char* error,size_t capacity);
bool PEResource_Read(const char* path,const char type[4],int id,unsigned char** bytes,size_t* length,char* error,size_t capacity);

typedef struct
{
	unsigned int samplesX,samplesZ,cellsPerChunk;
	float sizeX,sizeZ,chunkSize;
	PEColor color;
} PETerrainConfig;
typedef struct
{
	PETerrainConfig config;
	float* heights;
	uint8_t* splits;
	PEModel mesh;
	bool streamed;
	float minHeight,maxHeight;
} PETerrain;

void PETerrain_SetStreamingDefault(bool enabled);
bool PETerrain_Create(const PETerrainConfig* config,const float* heights,PETerrain* output,char* error,size_t capacity);
bool PETerrain_Retessellate(PETerrain* terrain,unsigned int cells,char* error,size_t capacity);
bool PETerrain_Sample(const PETerrain* terrain,float x,float z,float* height,PEVector* normal);
bool PETerrain_SplitAt(const PETerrain* terrain,float x,float z);
bool PETerrain_SetSplits(PETerrain* terrain,const uint8_t* splits,size_t count,char* error,size_t capacity);
void PETerrain_Dispose(PETerrain* terrain);

#ifdef __cplusplus
}
#endif
