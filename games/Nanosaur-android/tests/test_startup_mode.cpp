#define main nanosaur_original_main
#include "../src/Boot.cpp"
#undef main
#include <cassert>

Boolean gSkipToLevel;
int gStartLevelNum;
int gStartupExtremeOverride = -1;
char gCustomTerrainFile[512];

int main()
{
	assert(ParseExtremeMode(nullptr) == -1);
	assert(ParseExtremeMode("") == -1);
	assert(ParseExtremeMode("true") == -1);
	assert(ParseExtremeMode("1extra") == -1);
	assert(ParseExtremeMode("-1") == -1);
	assert(ParseExtremeMode("2") == -1);
	assert(ParseExtremeMode("0") == 0);
	assert(ParseExtremeMode("1") == 1);
	char program[] = "nanosaur", option[] = "--extreme", enabled[] = "1", disabled[] = "0";
	char* enableArgs[] = {program, option, enabled};
	ParseCommandLineArgs(3, enableArgs);
	assert(gStartupExtremeOverride == 1 && !gSkipToLevel);
	char* disableArgs[] = {program, option, disabled};
	ParseCommandLineArgs(3, disableArgs);
	assert(gStartupExtremeOverride == 0);
	char* missingArgs[] = {program, option};
	ParseCommandLineArgs(2, missingArgs);
	assert(gStartupExtremeOverride == 0);
	return 0;
}
