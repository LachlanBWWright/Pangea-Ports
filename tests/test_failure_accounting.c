#include "../shared/script/pangea_script.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

static const char* const kPath = "Data/Scripts/dist/failure-accounting.lua";

static void load_script(const char* source)
{
	PangeaScriptGameInfo game = {.gameId = "accounting", .gameName = "Failure accounting"};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	FILE* file = fopen(kPath, "w");
	assert(file);
	assert(fputs(source, file) >= 0);
	assert(fclose(file) == 0);
	assert(PangeaScript_SetStartupScript(kPath) == PANGEA_SCRIPT_OK);
	assert(PangeaScript_Reload() == PANGEA_SCRIPT_OK);
}

static PangeaScriptStatus frame(unsigned int number)
{
	PangeaScriptFrameContext context = {.frameNum = number};
	return PangeaScript_CallFrameHook(&context);
}

static void test_handled_rejections_remain_enabled(void)
{
	load_script("return {onFrame=function(ctx) for i=1,8 do "
		"local result=pangea.spawn.nativeResult('missing',{x=0,y=0,z=0}) "
		"assert(not result.ok) end local d=pangea.api.diagnostics() "
		"assert(d.commandRejections==ctx.frameNum*8 and d.callbackFailures==0) end}");
	for (unsigned int i = 1; i <= 8; i++)
	{
		assert(frame(i) == PANGEA_SCRIPT_OK);
		assert(!PangeaScript_GetStatusScriptsDisabled());
	}
	assert(PangeaScript_GetStatusErrorCount() == 64);
	PangeaScriptStatusInfo status;
	PangeaScript_GetStatusInfo(&status);
	assert(status.commandRejections == 64 && status.callbackFailures == 0);
	PangeaScript_Shutdown();
}

static void test_command_results_do_not_mask_callback_failures(void)
{
	load_script("return {onFrame=function() "
		"assert(not pangea.spawn.nativeResult('missing',{x=0,y=0,z=0}).ok) "
		"assert(pangea.level.setRulesControlled(true).ok) "
		"error('callback failed') end}");
	for (unsigned int i = 1; i <= 5; i++)
	{
		assert(frame(i) == PANGEA_SCRIPT_RUNTIME_ERROR);
		/* Successful commands between callbacks cannot reset their failure streak. */
		assert(PangeaScript_SetRulesScriptControlled(true) == PANGEA_SCRIPT_OK);
		assert(PangeaScript_GetStatusScriptsDisabled() == (i == 5));
	}
	int errors = PangeaScript_GetStatusErrorCount();
	assert(frame(6) == PANGEA_SCRIPT_RUNTIME_ERROR);
	assert(PangeaScript_GetStatusErrorCount() == errors);
	PangeaScript_Shutdown();
}

static void test_successful_callback_resets_streak(void)
{
	load_script("return {onFrame=function(ctx) "
		"if ctx.frameNum==5 then "
		"for i=1,8 do assert(not pangea.spawn.nativeResult('missing',{x=0,y=0,z=0}).ok) end "
		"else error('callback failed') end end}");
	for (unsigned int i = 1; i <= 10; i++)
	{
		assert(frame(i) == (i == 5 ? PANGEA_SCRIPT_OK : PANGEA_SCRIPT_RUNTIME_ERROR));
		assert(PangeaScript_GetStatusScriptsDisabled() == (i == 10));
	}
	PangeaScript_Shutdown();
}

static void test_absent_hook_does_not_mask_failures(void)
{
	load_script("return {onDamage=function() error('damage failed') end}");
	PangeaScriptDamageContext context = {.damage = 1};
	PangeaScriptDamageResult result;
	for (unsigned int i = 1; i <= 5; i++)
	{
		assert(frame(i) == PANGEA_SCRIPT_OK);
		assert(PangeaScript_CallDamageHook(&context, &result) == PANGEA_SCRIPT_RUNTIME_ERROR);
		assert(PangeaScript_GetStatusScriptsDisabled() == (i == 5));
	}
	PangeaScript_Shutdown();
}

static void test_command_paths_record_once(void)
{
	const struct { const char* statement; const char* command; const char* message; } cases[] = {
		{"assert(pangea.spawn.native('missing',v)==nil)", "pangea.spawn.native", "not registered"},
		{"assert(not pangea.spawn.nativeResult('missing',v).ok)", "pangea.spawn.native", "not registered"},
		{"assert(pangea.spawn.scripted('',v)==nil)", "pangea.spawn.scripted", "ID is required"},
		{"assert(not pangea.object.setPositionResult(h,v).ok)", "pangea.object.setPosition", "unknown or stale"},
		{"assert(not pangea.object.moveKinematic(h,v,'solid').ok)", "pangea.object.moveKinematic", "Kinematic movement requires"},
		{"assert(not pangea.player.setState(0,'missing',1).ok)", "pangea.player.setState", "Gameplay state is unavailable"},
		{"assert(not pangea.player.fire(0).ok)", "pangea.player.fire", "Player action is unavailable"},
		{"assert(not pangea.level.complete(0,true).ok)", "pangea.level.complete", "Requested completion outcome"},
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
	{
		char source[1024];
		snprintf(source, sizeof(source), "return {onFrame=function() "
			"local v={x=0,y=0,z=0} local h={id=123,generation=1} %s "
			"assert(pangea.level.setRulesControlled(true).ok) end}", cases[i].statement);
		load_script(source);
		assert(frame(1) == PANGEA_SCRIPT_OK);
		PangeaScriptStatusInfo status;
		PangeaScript_GetStatusInfo(&status);
		assert(status.commandRejections == 1 && status.callbackFailures == 0);
		PangeaScriptCommandTrace trace;
		PangeaScript_GetCommandTrace(&trace);
		assert(trace.commandCount == 2 && trace.entryCount == 2);
		PangeaScriptCommandTraceEntry entry;
		assert(PangeaScript_GetCommandTraceEntry(0, &entry));
		assert(strcmp(entry.commandId, cases[i].command) == 0 && entry.status != PANGEA_SCRIPT_OK);
		const char* inspector = PangeaScript_GetStatusInspectorJSON();
		assert(strstr(inspector, "\"kind\":\"none\""));
		assert(strstr(inspector, "\"commandRejections\":{\"count\":1,\"last\":{\"callback\":\"onFrame\""));
		assert(strstr(inspector, cases[i].message));
		PangeaScript_Shutdown();
	}
}

static void test_player_rejections_do_not_reuse_previous_errors(void)
{
	const struct { const char* statement; const char* command; const char* message; } cases[] = {
		{"pangea.player.setHealthResult(0,-1)", "setHealth", "Player command arguments are invalid"},
		{"pangea.player.setHealthResult('bad',1)", "setHealth", "Player index must be an integer"},
		{"pangea.player.setHealthResult(0,1)", "setHealth", "Player index is inactive or unavailable"},
		{"pangea.player.setPositionResult(0,{})", "setPosition", "Player position must contain finite x, y, and z values"},
		{"pangea.player.setWeaponQuantityResult('bad',0,1)", "setWeaponQuantity", "Player inventory arguments are invalid"},
		{"pangea.player.setKeyResult('bad',0,true)", "setKey", "Player key arguments are invalid"},
		{"pangea.player.setCloverCountResult('bad','red',1)", "setCloverCount", "Player clover arguments are invalid"},
		{"pangea.player.setHealth(0,-1)", "setHealth", "operation rejected"},
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
	{
		char source[1024];
		snprintf(source, sizeof(source), "return {onFrame=function() "
			"assert(not pangea.object.setPositionResult({id=123,generation=1},{x=0,y=0,z=0}).ok) "
			"%s end}", cases[i].statement);
		load_script(source);
		assert(frame(1) == PANGEA_SCRIPT_OK);
		char expected[256];
		snprintf(expected, sizeof(expected), "\"message\":\"pangea.player.%s: %s\"", cases[i].command, cases[i].message);
		assert(strstr(PangeaScript_GetStatusInspectorJSON(), expected));
		PangeaScriptStatusInfo status;
		PangeaScript_GetStatusInfo(&status);
		assert(status.commandRejections == 2 && status.callbackFailures == 0);
		PangeaScript_Shutdown();
	}
}

int main(void)
{
#ifdef __EMSCRIPTEN__
	EM_ASM({ FS.mkdirTree("Data/Scripts/dist"); });
#else
	assert(system("mkdir -p Data/Scripts/dist") == 0);
#endif
	test_handled_rejections_remain_enabled();
	test_command_results_do_not_mask_callback_failures();
	test_successful_callback_resets_streak();
	test_absent_hook_does_not_mask_failures();
	test_command_paths_record_once();
	test_player_rejections_do_not_reuse_previous_errors();
	assert(remove(kPath) == 0);
	puts("Failure accounting tests passed");
	return 0;
}
