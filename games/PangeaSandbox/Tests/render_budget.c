#include "render_budget.h"
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Failed line %d: %s\n",__LINE__,#x); return 1; } } while (0)
static unsigned int evictedOwner,evictedIndex,count;
static bool evictedTexture;
static void evict(const SandboxRenderEntry* entry)
{
	evictedOwner=entry->owner; evictedIndex=entry->index; evictedTexture=entry->texture; count++;
}

int main(void)
{
	SandboxRenderBudget budget={.limit=100};
	CHECK(Sandbox_RenderReserve(&budget,0,0,true,40,evict));
	CHECK(Sandbox_RenderReserve(&budget,1,0,false,40,evict));
	CHECK(Sandbox_RenderReserve(&budget,0,0,true,40,evict) && budget.bytes==80 && !count);
	CHECK(Sandbox_RenderReserve(&budget,2,1,false,40,evict));
	CHECK(count==1 && evictedOwner==1 && evictedIndex==0 && !evictedTexture && budget.bytes==80);
	CHECK(!Sandbox_RenderReserve(&budget,3,0,false,101,evict) && budget.bytes==80);
	Sandbox_RenderPin(&budget,0,0,true,true);
	CHECK(!Sandbox_RenderReserve(&budget,3,0,false,70,evict));
	CHECK(budget.bytes==40 && evictedOwner==2);
	Sandbox_RenderPin(&budget,0,0,true,false);
	CHECK(Sandbox_RenderReserve(&budget,3,0,false,70,evict));
	CHECK(evictedTexture && budget.bytes==70);
	SandboxRenderBudgetInfo info=Sandbox_RenderBudgetInfo(&budget);
	CHECK(info.meshes==1 && info.textures==0 && info.bytes<=info.limit && info.fallbacks==2);
	Sandbox_RenderForget(&budget,3,evict);
	CHECK(budget.bytes==0);
	for (unsigned int i=0;i<SANDBOX_RENDER_CACHE+1;i++) CHECK(Sandbox_RenderReserve(&budget,i,0,true,1,evict));
	CHECK(budget.bytes<=budget.limit);
	Sandbox_RenderForget(&budget,-1,evict);
	CHECK(!budget.bytes);
	budget.limit=1000;
	for (unsigned int i=0;i<SANDBOX_RENDER_CACHE+1;i++) CHECK(Sandbox_RenderReserve(&budget,i,0,true,1,evict));
	CHECK(budget.bytes==SANDBOX_RENDER_CACHE);
	Sandbox_RenderForget(&budget,-1,evict);
	CHECK(!budget.bytes);
	puts("Model GPU budget cache hits, LRU eviction, pinning, overflow and release passed");
	return 0;
}
