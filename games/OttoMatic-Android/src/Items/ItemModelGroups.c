#include "game.h"

int GetOttoPlantModelGroup(int variant)
{
	int level = LEVEL_NUM_FARM;
	if (variant >= 1 && variant <= 3) level = LEVEL_NUM_JUNGLE;
	else if (variant >= 4 && variant <= 6) level = LEVEL_NUM_CLOUD;
	else if (variant >= 7 && variant <= 8) level = LEVEL_NUM_FIREICE;
	return GetOttoLevelModelGroup(level);
}

int GetOttoPostModelGroup(int variant)
{
	static const int levels[] = {LEVEL_NUM_FARM,LEVEL_NUM_FARM,LEVEL_NUM_JUNGLE,LEVEL_NUM_APOCALYPSE,
		LEVEL_NUM_CLOUD,LEVEL_NUM_FIREICE,LEVEL_NUM_FIREICE,LEVEL_NUM_BRAINBOSS};
	if (variant < 0 || variant >= (int)(sizeof(levels)/sizeof(levels[0]))) return GetOttoLevelModelGroup(LEVEL_NUM_FARM);
	return GetOttoLevelModelGroup(levels[variant]);
}
