#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { SANDBOX_RENDER_CACHE=512, SANDBOX_MODEL_GPU_BYTES=128*1024*1024 };
typedef struct
{
	unsigned int owner,index;
	bool texture,pinned;
	size_t bytes;
	uint64_t touched;
} SandboxRenderEntry;
typedef struct
{
	SandboxRenderEntry entries[SANDBOX_RENDER_CACHE];
	size_t bytes,limit;
	uint64_t clock,evictions,fallbacks;
} SandboxRenderBudget;
typedef struct { size_t bytes,limit; unsigned int textures,meshes; uint64_t evictions,fallbacks; } SandboxRenderBudgetInfo;
typedef void (*SandboxRenderEvict)(const SandboxRenderEntry* entry);
extern SandboxRenderBudget gRenderBudget;
bool Sandbox_RenderReserve(SandboxRenderBudget* budget,unsigned int owner,unsigned int index,bool texture,size_t bytes,SandboxRenderEvict evict);
void Sandbox_RenderForget(SandboxRenderBudget* budget,int owner,SandboxRenderEvict evict);
void Sandbox_RenderPin(SandboxRenderBudget* budget,unsigned int owner,unsigned int index,bool texture,bool pinned);
SandboxRenderBudgetInfo Sandbox_RenderBudgetInfo(const SandboxRenderBudget* budget);
