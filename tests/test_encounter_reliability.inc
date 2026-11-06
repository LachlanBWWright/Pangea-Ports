static void test_checkpoint_reporting(PangeaScriptBackend* backend)
{
	char error[1024]={0};
	const char* source=
		"local p=require('pangea') return {onFrame=function() "
		"local s=p.level.state() s.score=7 s.label='123' s.large=9007199254740993 "
		"assert(p.level.captureCheckpoint().ok) "
		"s.score=99 s.nested={callback=function() end} "
		"local rejected=p.level.captureCheckpoint() "
		"assert(not rejected.ok and rejected.message:find('state.nested.callback',1,true),rejected.message) "
		"assert(p.level.restoreCheckpoint() and s.score==7 and s.label=='123' and s.large==9007199254740993 and not s.nested) "
		"s.cycle={} s.cycle.self=s.cycle assert(not p.level.captureCheckpoint().ok) "
		"s.cycle=nil s.invalid=0/0 assert(not p.level.captureCheckpoint().ok) "
		"s.invalid=nil s.largeList={} for i=1,2100 do s.largeList[i]=i end "
		"rejected=p.level.captureCheckpoint() assert(not rejected.ok and rejected.message:find('4096',1,true)) "
		"assert(p.level.restoreCheckpoint() and s.score==7 and not s.largeList) "
		"end}";
	assert(PangeaScriptBackend_Load(backend,source,error,sizeof(error))==PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame={.frameNum=1};
	PangeaScriptStatus status=PangeaScriptBackend_CallFrameHook(backend,&frame,error,sizeof(error));
	if (status!=PANGEA_SCRIPT_OK) fprintf(stderr,"checkpoint reporting: %s\n",error);
	assert(status==PANGEA_SCRIPT_OK);
}

static void test_subscription_reuse(PangeaScriptBackend* backend)
{
	char error[1024]={0};
	const char* source=
		"local p=require('pangea') return {onFrame=function() "
		"local group=assert(p.resources.create()) "
		"for i=1,600 do local id,status=group:on('churn',function() end) "
		"assert(id and status.ok) assert(p.events.isActive(id)) assert(p.events.off(id)) end "
		"local id=assert(group:on('group-off',function() end)) assert(group:off(id) and not p.events.isActive(id)) "
		"id=assert(group:on('wide-id',function() end)) "
		"assert(not p.events.isActive(id+4294967296) and not p.events.off(id+4294967296) and p.events.isActive(id)) assert(group:off(id)) "
		"local ids={} for i=1,128 do ids[i]=assert(p.events.on('capacity',function() end)) end "
		"local missing,status=p.events.on('capacity',function() end) assert(not missing and not status.ok) "
		"missing,status=group:on('capacity',function() end) assert(not missing and not status.ok) "
		"for _,sub in ipairs(ids) do assert(p.events.off(sub)) end "
		"missing,status=group:on('',function() end) assert(not missing and not status.ok) "
		"missing,status=p.events.once('invalid',false) assert(not missing and not status.ok) "
		"id=assert(p.events.once('one',function() end)) assert(p.events.emit('one')==1 and not p.events.isActive(id)) "
		"local received=0 "
		"p.events.once('failure',function() error('subscriber failed') end) "
		"p.events.once('failure',function() received=received+1 end) "
		"assert(not pcall(p.events.emit,'failure') and received==1) "
		"assert(group:clear().ok and p.api.diagnostics().activeSubscriptions==0) "
		"end}";
	assert(PangeaScriptBackend_Load(backend,source,error,sizeof(error))==PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame={.frameNum=1};
	PangeaScriptStatus status=PangeaScriptBackend_CallFrameHook(backend,&frame,error,sizeof(error));
	if (status!=PANGEA_SCRIPT_OK) fprintf(stderr,"subscription reuse: %s\n",error);
	assert(status==PANGEA_SCRIPT_OK);
}

static void test_scheduling_capacity_results(PangeaScriptBackend* backend)
{
	char error[1024]={0};
	const char* source=
		"local p=require('pangea') return {onFrame=function() "
		"local group=assert(p.resources.create()) local timers,tasks={},{} "
		"for i=1,128 do local id,status=p.time.after(10,function() end) assert(id and status.ok) timers[i]=id end "
		"local id,status=group:every(1,function() end) assert(not id and not status.ok and status.reason=='budget-exceeded') "
		"for _,timer in ipairs(timers) do assert(p.time.cancel(timer)) end "
		"id,status=p.time.every(0,function() end) assert(not id and not status.ok) "
		"id,status=p.time.after(0/0,function() end) assert(not id and not status.ok) "
		"for i=1,64 do local task,status=p.task.start(function() p.task.wait(10) end) assert(task and status.ok) tasks[i]=task end "
		"id,status=group:task(function() end) assert(not id and not status.ok and status.reason=='budget-exceeded') "
		"for _,task in ipairs(tasks) do assert(p.task.cancel(task)) end "
		"id,status=p.task.start(false) assert(not id and not status.ok) "
		"id,status=group:every(.1,function() end) assert(id and status.ok) "
		"id,status=group:task(function() p.task.wait(10) end) assert(id and status.ok) "
		"assert(group:clear().ok and p.api.diagnostics().activeTimers==0 and p.api.diagnostics().activeTasks==0) "
		"end}";
	assert(PangeaScriptBackend_Load(backend,source,error,sizeof(error))==PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame={.frameNum=1};
	PangeaScriptStatus status=PangeaScriptBackend_CallFrameHook(backend,&frame,error,sizeof(error));
	if (status!=PANGEA_SCRIPT_OK) fprintf(stderr,"scheduling results: %s\n",error);
	assert(status==PANGEA_SCRIPT_OK);
}

static void test_notice_failure_isolation(const PangeaScriptGameInfo* game)
{
	Actor actor={.health=1};
	const PangeaScriptObjectOps ops={.getPosition=get_position,.getHealth=get_health};
	const PangeaScriptObjectRegistration registration={.nativeObject=&actor,.ops=&ops,.objectType="watch-test",.capabilityLevel=PANGEA_SCRIPT_CAPABILITY_FULL};
	PangeaScriptObjectHandle handle;
	assert(PangeaScript_RegisterObject(&registration,&handle)==PANGEA_SCRIPT_OK);
	PangeaScriptObjectNotice ignored;
	while (PangeaScript_PollObjectNotice(&ignored)) {}
	char source[4096],error[1024]={0};
	snprintf(source,sizeof(source),
		"local p=require('pangea') local order={} local configured=false return {onFrame=function(ctx) "
		"if configured then assert(table.concat(order,',')=='carried,death,delivered,removed',table.concat(order,',')) return end "
		"configured=true local h={id=%d,generation=%u} "
		"local a=assert(p.resources.create()) local b=assert(p.resources.create()) "
		"assert(a:watch(h,{onDeath=function() error('watch failed') end,onRemoved=function() error('removal failed') end}).ok) "
		"assert(b:watch(h,{onDeath=function() order[#order+1]='death' end,onRemoved=function() order[#order+1]='removed' end}).ok) "
		"a:on('player.carried',function() error('interaction failed') end) "
		"b:on('player.carried',function() order[#order+1]='carried' end) "
		"b:on('player.delivered',function() order[#order+1]='delivered' end) "
		"end}",handle.id,handle.generation);
	PangeaScriptBackend* backend=PangeaScriptBackend_Create(game);
	assert(backend && PangeaScriptBackend_Load(backend,source,error,sizeof(error))==PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame={.frameNum=1};
	assert(PangeaScriptBackend_CallFrameHook(backend,&frame,error,sizeof(error))==PANGEA_SCRIPT_OK);
	PangeaScript_NotifyInteraction("carried",0,handle);
	PangeaScript_MarkObjectDead(handle);
	PangeaScript_NotifyInteraction("delivered",0,handle);
	assert(PangeaScript_UnregisterObject(handle));
	frame.frameNum=2;
	assert(PangeaScriptBackend_CallFrameHook(backend,&frame,error,sizeof(error))==PANGEA_SCRIPT_RUNTIME_ERROR);
	frame.frameNum=3;
	PangeaScriptStatus status=PangeaScriptBackend_CallFrameHook(backend,&frame,error,sizeof(error));
	if (status!=PANGEA_SCRIPT_OK) fprintf(stderr,"notice isolation: %s\n",error);
	assert(status==PANGEA_SCRIPT_OK);
	PangeaScriptBackend_Destroy(backend);
}

static void test_notice_budget_resume(const PangeaScriptGameInfo* game)
{
	Actor actor={.health=1};
	const PangeaScriptObjectOps ops={.getPosition=get_position,.getHealth=get_health};
	const PangeaScriptObjectRegistration registration={.nativeObject=&actor,.ops=&ops,.objectType="budget-watch",.capabilityLevel=PANGEA_SCRIPT_CAPABILITY_FULL};
	PangeaScriptObjectHandle handle;
	assert(PangeaScript_RegisterObject(&registration,&handle)==PANGEA_SCRIPT_OK);
	char source[2048],error[1024]={0};
	snprintf(source,sizeof(source),
		"local p=require('pangea') local configured=false local deaths,removals=0,0 return {onFrame=function() "
		"if configured then assert(deaths==1 and removals==1,'pending notices lost') return end configured=true "
		"local h={id=%d,generation=%u} local a=assert(p.resources.create()) local b=assert(p.resources.create()) "
		"a:watch(h,{onDeath=function() while true do end end}) "
		"b:watch(h,{onDeath=function() deaths=deaths+1 end,onRemoved=function() removals=removals+1 end}) "
		"end}",handle.id,handle.generation);
	PangeaScriptBackend* backend=PangeaScriptBackend_Create(game);
	assert(backend && PangeaScriptBackend_Load(backend,source,error,sizeof(error))==PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame={.frameNum=1};
	assert(PangeaScriptBackend_CallFrameHook(backend,&frame,error,sizeof(error))==PANGEA_SCRIPT_OK);
	PangeaScript_MarkObjectDead(handle);
	assert(PangeaScript_UnregisterObject(handle));
	frame.frameNum=2;
	assert(PangeaScriptBackend_CallFrameHook(backend,&frame,error,sizeof(error))==PANGEA_SCRIPT_BUDGET_EXCEEDED);
	frame.frameNum=3;
	PangeaScriptStatus status=PangeaScriptBackend_CallFrameHook(backend,&frame,error,sizeof(error));
	if (status!=PANGEA_SCRIPT_OK) fprintf(stderr,"notice resume: %s\n",error);
	assert(status==PANGEA_SCRIPT_OK);
	PangeaScriptBackend_Destroy(backend);
}

static void test_encounter_reliability(const PangeaScriptGameInfo* game)
{
	PangeaScriptBackend* backend=PangeaScriptBackend_Create(game);
	assert(backend);
	test_checkpoint_reporting(backend);
	test_subscription_reuse(backend);
	test_scheduling_capacity_results(backend);
	PangeaScriptBackend_Destroy(backend);
	test_notice_failure_isolation(game);
	test_notice_budget_resume(game);
}
