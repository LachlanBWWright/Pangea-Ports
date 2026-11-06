#include "../shared/script/pangea_script_native_cost.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static double now;
static double fake_clock(void) { return now; }
static char bytes[65536];
static const char* inspect(void)
{
	PangeaInspectorJSON json = {bytes, sizeof(bytes), 0, false};
	PangeaNativeCosts_Write(&json);
	assert(!json.overflow);
	return bytes;
}
static bool terrain(float x, float z, PangeaScriptTerrainSample* output)
{
	(void)z;
	now += x == 0 ? 4 : 3.5;
	output->normal.y = 1;
	return true;
}
static void measure(const char* source, int id, unsigned int generation, double duration)
{
	PangeaNativeMeasurement measurement = PangeaNativeCosts_Begin(PANGEA_NATIVE_TERRAIN, source, (PangeaScriptObjectHandle){id, generation});
	now += duration;
	PangeaNativeCosts_End(measurement);
}
static void test_history(void)
{
	PangeaNativeCosts_Reset();
	measure("startup.lua", 0, 0, 1);
	for (unsigned int frame = 0; frame < 65; frame++)
	{
		PangeaNativeCosts_Frame(1, frame);
		measure("same.lua", 1, frame < 30 ? 1 : 2, 1);
	}
	assert(strstr(inspect(), "\"capacity\":60,\"frames\":60,\"level\":1,\"history\":[{\"frame\":5"));
	assert(strstr(bytes, "\"object\":{\"id\":1,\"generation\":1},\"calls\":25"));
	assert(strstr(bytes, "\"object\":{\"id\":1,\"generation\":2},\"calls\":35"));
	assert(strstr(bytes, "\"unattributedCalls\":0"));
	PangeaNativeCosts_Frame(2, 65);
	assert(strstr(inspect(), "\"capacity\":60,\"frames\":1,\"level\":2"));
	measure("reload.lua", 1, 3, 2);
	measure("reload.lua", 1, 3, 3);
	assert(strstr(inspect(), "\"object\":{\"id\":1,\"generation\":3},\"calls\":2,\"milliseconds\":5,\"maxMilliseconds\":3,\"slowCalls\":2"));
	PangeaNativeCosts_Frame(2, 1);
	assert(strstr(inspect(), "\"capacity\":60,\"frames\":1"));
	PangeaNativeCosts_Reset();
	assert(strstr(inspect(), "\"capacity\":60,\"frames\":0"));
}
static void test_history_overflow_and_nested(void)
{
	PangeaNativeCosts_Reset();
	PangeaNativeCosts_Frame(1, 1);
	PangeaNativeMeasurement outer = PangeaNativeCosts_Begin(PANGEA_NATIVE_SPAWN, "outer.lua", (PangeaScriptObjectHandle){1, 1});
	measure("inner.lua", 2, 1, 3);
	now += 2;
	PangeaNativeCosts_End(outer);
	assert(strstr(inspect(), "\"calls\":2,\"milliseconds\":8"));
	PangeaNativeCosts_Reset();
	for (unsigned int frame = 1; frame <= 3; frame++)
	{
		PangeaNativeCosts_Frame(1, frame);
		for (int id = 1; id <= 33; id++) measure("many.lua", id + (frame - 1) * 33, 1, 1);
	}
	assert(strstr(inspect(), "\"truncated\":true,\"sourceTruncated\":false,\"unattributedCalls\":35,\"unattributedMilliseconds\":35"));
	char longSource[200]; memset(longSource, 'a', sizeof(longSource)); longSource[199] = 0;
	measure(longSource, 1, 1, 2);
	assert(strstr(inspect(), "\"sourceTruncated\":true,\"unattributedCalls\":36,\"unattributedMilliseconds\":37"));
}
static void test_accounting(void)
{
	PangeaNativeCosts_Reset();
	PangeaNativeCosts_Frame(2, 10);
	PangeaNativeMeasurement first = PangeaNativeCosts_Begin(PANGEA_NATIVE_SPAWN, "@first.lua", (PangeaScriptObjectHandle){1, 2});
	now += 1.25;
	PangeaNativeCosts_End(first);
	PangeaNativeMeasurement second = PangeaNativeCosts_Begin(PANGEA_NATIVE_SPAWN, "@slow.lua", (PangeaScriptObjectHandle){3, 4});
	now += 4;
	PangeaNativeCosts_End(second);
	assert(strstr(inspect(), "\"calls\":2,\"milliseconds\":5.25"));
	assert(strstr(bytes, "\"maxMilliseconds\":4,\"slowCalls\":1,\"source\":\"@slow.lua\""));
	assert(strstr(bytes, "\"object\":{\"id\":3,\"generation\":4}"));
	PangeaNativeCosts_Frame(2, 10);
	assert(strstr(inspect(), "\"current\":{\"level\":2,\"frame\":10,\"calls\":2"));
	PangeaNativeCosts_Frame(2, 11);
	assert(strstr(inspect(), "\"current\":{\"level\":2,\"frame\":11,\"calls\":0"));
	assert(strstr(bytes, "\"previous\":{\"level\":2,\"frame\":10,\"calls\":2"));
	PangeaNativeMeasurement backwards = PangeaNativeCosts_Begin(PANGEA_NATIVE_TILE, NULL, (PangeaScriptObjectHandle){0});
	now -= 10;
	PangeaNativeCosts_End(backwards);
	assert(strstr(inspect(), "\"operation\":\"world.sampleTile\",\"calls\":1,\"milliseconds\":0"));
}
static void test_native_boundary(void)
{
	PangeaScriptGameplayOps gameplay = {.sampleTerrain = terrain};
	PangeaScriptGameInfo game = {.gameId = "OttoMatic-Android", .gameName = "Native costs", .gameplay = &gameplay};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	FILE* script = fopen("native-cost-test.lua", "w");
	assert(script);
	assert(fputs("return {onFrame=function() for i=1,3 do pangea.world.sampleTerrain(i,i) end end,onObjectFrame=function(ctx) if ctx.event=='update' then pangea.world.sampleTerrain(0,0) end end}", script) >= 0);
	assert(fclose(script) == 0);
	assert(PangeaScript_SetStartupScript("native-cost-test.lua") == PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame = {.levelNum = 1, .frameNum = 7};
	assert(PangeaScript_CallFrameHook(&frame) == PANGEA_SCRIPT_OK);
	const char* json = PangeaScript_GetStatusInspectorJSON();
	assert(strstr(json, "\"nativeCosts\":{\"current\":{\"level\":1,\"frame\":7,\"calls\":3,\"milliseconds\":10.5"));
	assert(strstr(json, "\"source\":\"@Data/Scripts/dist/main.lua\""));
	assert(strstr(json, "\"slowCalls\":3"));
	PangeaScriptObjectHandle object;
	assert(PangeaScript_RegisterScriptedObject("cost.owner", 0, 0, 0, &object) == PANGEA_SCRIPT_OK);
	assert(PangeaScript_CallObjectEvent(object, &frame, "update") == PANGEA_SCRIPT_OK);
	json = PangeaScript_GetStatusInspectorJSON();
	assert(strstr(json, "\"calls\":4,\"milliseconds\":14.5"));
	char owner[128];
	snprintf(owner, sizeof(owner), "\"object\":{\"id\":%d,\"generation\":%u}", object.id, object.generation);
	assert(strstr(json, owner));
	PangeaScript_Shutdown();
	assert(remove("native-cost-test.lua") == 0);
}
static bool visit_dense_geometry(const PangeaScriptBounds* bounds, PangeaScriptSurface surface,
	PangeaScriptGeometryVisitor visitor, void* context)
{
	(void)bounds; (void)surface;
	PangeaScriptTriangle triangle = {.vertices = {{-1, 0, -1}, {1, 0, -1}, {0, 0, 1}}, .surface = PANGEA_SCRIPT_SURFACE_TERRAIN};
	for (int i = 0; i < 4096; i++) if (!visitor(&triangle, context)) return false;
	return true;
}
static void benchmark_native_queries(void)
{
	PangeaNativeCosts_SetClock(NULL);
	PangeaScriptGameplayOps gameplay = {.visitGeometry = visit_dense_geometry, .geometrySurfaces = 1u << PANGEA_SCRIPT_SURFACE_TERRAIN};
	PangeaScriptGameInfo game = {.gameId = "OttoMatic-Android", .gameName = "Native query benchmark", .gameplay = &gameplay};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	PangeaScriptVector3 from = {0, 10, 0}, to = {0, -10, 0};
	PangeaScriptCollisionHit hit;
	for (int i = 0; i < 100; i++)
	{
		assert(PangeaScript_RaycastResult(&from, &to, "terrain", (PangeaScriptObjectHandle){0}, &hit) == PANGEA_SCRIPT_OK);
		assert(hit.surface == PANGEA_SCRIPT_SURFACE_TERRAIN);
	}
	assert(strstr(inspect(), "\"operation\":\"world.geometry\",\"calls\":100"));
	printf("Native raycast benchmark (100 x 4096 actual triangle intersections): %s\n", bytes);
	PangeaScript_Shutdown();
}
int main(void)
{
	PangeaNativeCosts_SetClock(fake_clock);
	test_accounting(); test_history(); test_history_overflow_and_nested(); test_native_boundary();
	PangeaNativeCosts_SetClock(NULL);
	benchmark_native_queries();
	puts("Native costs: deterministic frame accounting and actual Lua/native boundary passed");
	return 0;
}
