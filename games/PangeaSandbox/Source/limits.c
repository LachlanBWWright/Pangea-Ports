#include "sandbox.h"
#include "engine_limits.h"
#include <stdio.h>

static int actorLimit=256,modelLimit=16;
static size_t modelBudget=128u*1024u*1024u;
static PEPackageScriptBudgets scriptBudgets={16u*1024u*1024u,1000000,100000,50000,1000000};
int Sandbox_LimitsActors(void) { return actorLimit; }
int Sandbox_LimitsModels(void) { return modelLimit; }
size_t Sandbox_LimitsModelBytes(void) { return modelBudget; }
PEPackageLimits Sandbox_LimitsInfo(void) { return (PEPackageLimits){(unsigned)actorLimit,(unsigned)modelLimit,(unsigned)modelBudget}; }
PEPackageScriptBudgets Sandbox_ScriptBudgetsInfo(void) { return scriptBudgets; }

PangeaScriptRuntimeLimits Sandbox_ScriptRuntimeLimits(void)
{
	return (PangeaScriptRuntimeLimits){scriptBudgets.memoryBytes,(int)scriptBudgets.loadInstructions,(int)scriptBudgets.eventInstructions,
		(int)scriptBudgets.frameInstructions,(int)scriptBudgets.aggregateFrameInstructions};
}

bool Sandbox_StageScriptBudgets(PEPackageScriptBudgets budgets,char* error,size_t capacity)
{
	if (budgets.memoryBytes<1024u*1024u || budgets.memoryBytes>512u*1024u*1024u || budgets.loadInstructions<1000 || budgets.loadInstructions>500000000 ||
		budgets.eventInstructions<1000 || budgets.eventInstructions>500000000 || budgets.frameInstructions<1000 || budgets.frameInstructions>5000000 ||
		budgets.aggregateFrameInstructions<budgets.frameInstructions || budgets.aggregateFrameInstructions>50000000)
	{ snprintf(error,capacity,"Package script budgets exceed bounded engine capacity"); return false; }
	scriptBudgets=budgets; return true;
}

bool Sandbox_StageLimits(PEPackageLimits limits,char* error,size_t capacity)
{
	if (limits.actors<1 || limits.actors>SANDBOX_ACTORS || limits.models<1 || limits.models>SANDBOX_MODELS ||
		limits.modelBytes<1024u*1024u || limits.modelBytes>1024u*1024u*1024u)
	{ snprintf(error,capacity,"Package limits are outside engine capacity"); return false; }
	actorLimit=(int)limits.actors; modelLimit=(int)limits.models; modelBudget=limits.modelBytes; return true;
}

bool Sandbox_ConfigureLimits(int actors,int models,size_t bytes,char* error,size_t capacity)
{
	if (actors<1 || actors>SANDBOX_ACTORS || models<1 || models>SANDBOX_MODELS || bytes<1024u*1024u || bytes>1024u*1024u*1024u)
	{ snprintf(error,capacity,"Limits require actors 1..%d, models 1..%d, modelBytes 1 MiB..1 GiB",SANDBOX_ACTORS,SANDBOX_MODELS); return false; }
	for (int i=actors;i<SANDBOX_ACTORS;i++) if (gWorld.actors[i].active)
	{ snprintf(error,capacity,"Actor capacity would exclude a live actor"); return false; }
	size_t used=0;
	for (int i=0;i<SANDBOX_MODELS;i++)
	{
		if (i>=models && gWorld.models[i].meshCount)
		{ snprintf(error,capacity,"Model capacity would exclude a loaded asset"); return false; }
		used+=gWorld.models[i].allocatedBytes;
	}
	if (used>bytes) { snprintf(error,capacity,"Model budget is below live asset memory"); return false; }
	actorLimit=actors; modelLimit=models; modelBudget=bytes; return true;
}
