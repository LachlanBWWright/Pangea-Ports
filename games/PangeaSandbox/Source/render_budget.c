#include "render_budget.h"
#include <string.h>

SandboxRenderBudget gRenderBudget={.limit=SANDBOX_MODEL_GPU_BYTES};

static void remove_entry(SandboxRenderBudget* budget,int slot,SandboxRenderEvict evict)
{
	SandboxRenderEntry* entry=&budget->entries[slot];
	if (!entry->bytes) return;
	if (evict) evict(entry);
	budget->bytes-=entry->bytes;
	memset(entry,0,sizeof(*entry));
	budget->evictions++;
}

bool Sandbox_RenderReserve(SandboxRenderBudget* budget,unsigned int owner,unsigned int index,bool texture,size_t bytes,SandboxRenderEvict evict)
{
	if (!bytes || bytes>budget->limit) { budget->fallbacks++; return false; }
	for (int i=0;i<SANDBOX_RENDER_CACHE;i++)
	{
		SandboxRenderEntry* entry=&budget->entries[i];
		if (!entry->bytes || entry->owner!=owner || entry->index!=index || entry->texture!=texture) continue;
		if (entry->bytes==bytes) { entry->touched=++budget->clock; return true; }
		remove_entry(budget,i,evict);
		break;
	}
	int slot=-1;
	while (slot<0 || bytes>budget->limit-budget->bytes)
	{
		int oldest=-1;
		for (int i=0;i<SANDBOX_RENDER_CACHE;i++)
		{
			if (!budget->entries[i].bytes) { slot=i; continue; }
			if (!budget->entries[i].pinned && (oldest<0 || budget->entries[i].touched<budget->entries[oldest].touched)) oldest=i;
		}
		if (slot>=0 && bytes<=budget->limit-budget->bytes) break;
		if (oldest<0) { budget->fallbacks++; return false; }
		remove_entry(budget,oldest,evict); slot=oldest;
	}
	budget->entries[slot]=(SandboxRenderEntry){.owner=owner,.index=index,.texture=texture,.bytes=bytes,.touched=++budget->clock};
	budget->bytes+=bytes;
	return true;
}

void Sandbox_RenderPin(SandboxRenderBudget* budget,unsigned int owner,unsigned int index,bool texture,bool pinned)
{
	for (int i=0;i<SANDBOX_RENDER_CACHE;i++)
	{
		SandboxRenderEntry* entry=&budget->entries[i];
		if (entry->bytes && entry->owner==owner && entry->index==index && entry->texture==texture) entry->pinned=pinned;
	}
}

void Sandbox_RenderForget(SandboxRenderBudget* budget,int owner,SandboxRenderEvict evict)
{
	for (int i=0;i<SANDBOX_RENDER_CACHE;i++)
		if (owner<0 || budget->entries[i].owner==(unsigned int)owner) remove_entry(budget,i,evict);
}

SandboxRenderBudgetInfo Sandbox_RenderBudgetInfo(const SandboxRenderBudget* budget)
{
	SandboxRenderBudgetInfo info={.bytes=budget->bytes,.limit=budget->limit,.evictions=budget->evictions,.fallbacks=budget->fallbacks};
	for (int i=0;i<SANDBOX_RENDER_CACHE;i++)
	{
		const SandboxRenderEntry* entry=&budget->entries[i];
		if (!entry->bytes) continue;
		if (entry->texture) info.textures++; else info.meshes++;
	}
	return info;
}
