#include <assert.h>
#include <setjmp.h>
#include "game.h"

static jmp_buf constructionBoundary;
static long admittedX;
static long admittedZ;

/* Stop at the first asset-dependent engine call after the native admission checks. */
static _Noreturn ObjNode* ReachCornConstruction(long x, long z)
{
	admittedX = x;
	admittedZ = z;
	longjmp(constructionBoundary, 1);
}

#define MakeEnemySkeleton(skeleton, x, z, scale, rotation, movement) ReachCornConstruction(x, z)
#include "../src/Enemies/Farm/Enemy_Corn.c"

_Static_assert(PANGEA_ENABLE_ENEMY_LIMITS == OTTO_TEST_LIMITS_ENABLED,
	"Admission fixtures must exercise their requested production build option");

int gNumEnemies;
int gMaxEnemies;
int gNumEnemyOfKind[NUM_ENEMY_KINDS];

static void CheckAdmission(int total, int cornCount, Byte flags, Boolean expected)
{
	TerrainItemEntryType item = {0};
	item.parm[3] = flags;
	gNumEnemies = total;
	gMaxEnemies = 16;
	gNumEnemyOfKind[ENEMY_KIND_CORN] = cornCount;
	admittedX = admittedZ = -1;
	if (setjmp(constructionBoundary) == 0)
	{
		assert(!AddEnemy_Corn(&item, 123, 456));
		assert(!expected);
		assert(admittedX == -1 && admittedZ == -1);
		return;
	}
	assert(expected);
	assert(admittedX == 123 && admittedZ == 456);
}

int main(void)
{
	CheckAdmission(15, MAX_CORNS - 1, 0, true);
	CheckAdmission(16, 0, 0, !OTTO_TEST_LIMITS_ENABLED);
	CheckAdmission(17, 0, 0, !OTTO_TEST_LIMITS_ENABLED);
	CheckAdmission(0, MAX_CORNS, 0, !OTTO_TEST_LIMITS_ENABLED);
	CheckAdmission(0, MAX_CORNS + 1, 0, !OTTO_TEST_LIMITS_ENABLED);
	CheckAdmission(0, MAX_CORNS, 1, true);
	CheckAdmission(0, MAX_CORNS + 1, 1, true);
	CheckAdmission(16, MAX_CORNS, 1, !OTTO_TEST_LIMITS_ENABLED);
	CheckAdmission(17, MAX_CORNS + 1, 1, !OTTO_TEST_LIMITS_ENABLED);
	return 0;
}
