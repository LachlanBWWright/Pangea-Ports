#include "pangea_script_backend.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static PangeaScriptRuntimeLimits requested={64u*1024u*1024u,10000000,2000000,50000,50000};
static PangeaScriptRuntimeLimits limits(void) { return requested; }
static const char* expensive="local total=0 for i=1,500000 do total=total+i end return {onLevelStart=function() local n=0 for i=1,100000 do n=n+i end end,onFrame=function() local n=0 for i=1,100000 do n=n+i end end}";
static const char* memory="local payload=string.rep('x',20*1024*1024) return {onLevelStart=function() assert(#payload==20*1024*1024) end}";

int main(void)
{
	char error[2048]={0},jsonBytes[65536];
	PangeaScriptGameInfo game={.gameId="budget-tests",.gameName="Bounded script loading"};
	PangeaScriptBackend* standard=PangeaScriptBackend_Create(&game); assert(standard);
	assert(PangeaScriptBackend_Load(standard,expensive,error,sizeof(error))==PANGEA_SCRIPT_BUDGET_EXCEEDED);
	assert(PangeaScriptBackend_Load(standard,memory,error,sizeof(error))==PANGEA_SCRIPT_BUDGET_EXCEEDED);
	PangeaScriptBackend_Destroy(standard);
	game.getRuntimeLimits=limits;
	PangeaScriptBackend* expanded=PangeaScriptBackend_Create(&game); assert(expanded);
	assert(PangeaScriptBackend_Load(expanded,memory,error,sizeof(error))==PANGEA_SCRIPT_OK);
	assert(PangeaScriptBackend_Load(expanded,expensive,error,sizeof(error))==PANGEA_SCRIPT_OK);
	PangeaScriptLevelContext level={0};
	assert(PangeaScriptBackend_CallLevelHook(expanded,PANGEA_SCRIPT_HOOK_LEVEL_START,&level,error,sizeof(error))==PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame={.frameNum=1,.deltaSeconds=.016f};
	assert(PangeaScriptBackend_CallFrameHook(expanded,&frame,error,sizeof(error))==PANGEA_SCRIPT_BUDGET_EXCEEDED);
	assert(PangeaScriptBackend_CallLevelHook(expanded,PANGEA_SCRIPT_HOOK_LEVEL_START,&level,error,sizeof(error))==PANGEA_SCRIPT_OK);
	PangeaInspectorJSON json={jsonBytes,sizeof(jsonBytes),0,false};
	PangeaScriptBackend_WriteInspector(expanded,&json);
	assert(!json.overflow && strstr(jsonBytes,"\"memoryLimitBytes\":67108864") && strstr(jsonBytes,"\"eventBudget\":2000000") && strstr(jsonBytes,"\"frameBudget\":50000"));
	/* A staged VM captures its own limits; changing host configuration cannot mutate the running VM. */
	requested.eventInstructions=1000;
	PangeaScriptBackend* staged=NULL;
	assert(PangeaScriptBackend_Stage(expanded,"return {onLevelStart=function() local n=0 for i=1,10000 do n=n+i end end}",&staged,error,sizeof(error))==PANGEA_SCRIPT_OK);
	assert(PangeaScriptBackend_CallLevelHook(staged,PANGEA_SCRIPT_HOOK_LEVEL_START,&level,error,sizeof(error))==PANGEA_SCRIPT_BUDGET_EXCEEDED);
	PangeaScriptBackend_Destroy(staged);
	PangeaScriptBackend_Destroy(expanded);
	requested.frameInstructions=-1;
	PangeaScriptBackend* invalid=PangeaScriptBackend_Create(&game); assert(invalid);
	assert(PangeaScriptBackend_Load(invalid,expensive,error,sizeof(error))==PANGEA_SCRIPT_BUDGET_EXCEEDED);
	PangeaScriptBackend_Destroy(invalid);
	puts("Per-VM script loading and callback budgets preserve default frame protection");
	return 0;
}
