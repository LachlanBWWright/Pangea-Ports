#include "../Source/System/Main.c"

#include <assert.h>
#include "directplayers.h"

Byte gNumPlayers;
int gCmdPlayerCount = 1;

int main(void)
{
	const struct { short level; short mode; } cases[] = {
		{LEVEL_NUM_ADVENTURE1, VS_MODE_NONE},
		{LEVEL_NUM_ADVENTURE2, VS_MODE_NONE},
		{LEVEL_NUM_ADVENTURE3, VS_MODE_NONE},
		{LEVEL_NUM_RACE1, VS_MODE_RACE},
		{LEVEL_NUM_RACE2, VS_MODE_RACE},
		{LEVEL_NUM_BATTLE1, VS_MODE_BATTLE},
		{LEVEL_NUM_BATTLE2, VS_MODE_BATTLE},
		{LEVEL_NUM_FLAG1, VS_MODE_CAPTURETHEFLAG},
		{LEVEL_NUM_FLAG2, VS_MODE_CAPTURETHEFLAG},
	};
	for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
	{
		gCmdPlayerCount = 1;
		gNumPlayers = 2;
		gVSMode = cases[i].mode == VS_MODE_NONE ? VS_MODE_RACE : VS_MODE_NONE;
		ConfigureOfflineDirectLevel(cases[i].level);
		assert(gNumPlayers == 1);
		assert(gVSMode == cases[i].mode);
		gCmdPlayerCount = 2;
		ConfigureOfflineDirectLevel(cases[i].level);
		assert(gNumPlayers == (cases[i].mode == VS_MODE_NONE ? 1 : 2));
		assert(gVSMode == cases[i].mode);
		gCmdPlayerCount = 3;
		ConfigureOfflineDirectLevel(cases[i].level);
		assert(gNumPlayers == 1);
	}
	const char* invalid[] = {NULL, "", "0", "3", "-2", "2players", "02", "2.0", "2 ", " 2", "999999999999999999999"};
	for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++)
		assert(ParseDirectPlayerCount(invalid[i]) == 1);
	assert(ParseDirectPlayerCount("1") == 1);
	assert(ParseDirectPlayerCount("2") == 2);
	return 0;
}
