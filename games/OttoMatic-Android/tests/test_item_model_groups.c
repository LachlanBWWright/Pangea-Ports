#include "game.h"
#include <assert.h>

int gLevelNum;

int main(void)
{
	for (gLevelNum = 0; gLevelNum < NUM_LEVELS; gLevelNum++)
		assert(GetOttoCurrentModelGroup() == MODEL_GROUP_LEVEL_BANK_BASE + gLevelNum);
	const int plants[] = {LEVEL_NUM_FARM,LEVEL_NUM_JUNGLE,LEVEL_NUM_JUNGLE,LEVEL_NUM_JUNGLE,
		LEVEL_NUM_CLOUD,LEVEL_NUM_CLOUD,LEVEL_NUM_CLOUD,LEVEL_NUM_FIREICE,LEVEL_NUM_FIREICE};
	for (int i = 0; i < 9; i++) assert(GetOttoPlantModelGroup(i) == MODEL_GROUP_LEVEL_BANK_BASE + plants[i]);
	const int posts[] = {LEVEL_NUM_FARM,LEVEL_NUM_FARM,LEVEL_NUM_JUNGLE,LEVEL_NUM_APOCALYPSE,
		LEVEL_NUM_CLOUD,LEVEL_NUM_FIREICE,LEVEL_NUM_FIREICE,LEVEL_NUM_BRAINBOSS};
	for (int i = 0; i < 8; i++) assert(GetOttoPostModelGroup(i) == MODEL_GROUP_LEVEL_BANK_BASE + posts[i]);
	return 0;
}
