#include "myglobals.h"
#include "externs.h"
#include "enemy.h"
#include "enemy3.h"
#include <assert.h>
#include <limits.h>

int gNumEnemies;
short gEnemyFreezeTimer, gSoundNum_GummyHaha;
long gFrames, gMyX, gMyY, gDX, gDY;
MikeFixed gX, gY;
ObjNode* gThisNodePtr;
ObjNode* gMyNodePtr;

static ObjNode shapes[8];
static int allocations;
static bool allocationWorks = true;

_Static_assert(sizeof(((PlayerSaveType*)0)->numEnemies) == sizeof(int), "Enemy snapshots must retain the full counter");

ObjNode* MakeNewShape(long group, long type, long animation, short x, short y, short z, void (*move)(void), Boolean relative)
{
	(void)group; (void)type; (void)animation; (void)move; (void)relative;
	if (!allocationWorks) return NULL;
	assert(allocations < 8);
	ObjNode* object = &shapes[allocations++];
	*object = (ObjNode){0};
	object->X.Int = x;
	object->Y.Int = y;
	object->Z = z;
	return object;
}

void CalcObjectBox2(ObjNode* object) { assert(object); }
void CalcEnemyScatterOffset(ObjNode* object) { assert(object); }
void MoveFrozenEnemy(void) {}
Boolean TrackEnemy(void) { return true; }
void GetObjectInfo(void) {}
Boolean DoEnemyCollisionDetect(unsigned long flags) { (void)flags; return false; }
void UpdateEnemy(void) {}
unsigned long MyRandomLong(void) { return 1; }
long Absolute(long value) { return value < 0 ? -value : value; }
void SwitchAnim(ObjNode* object, short animation) { (void)object; (void)animation; }
void MoveMessage(void) {}
short PlaySound(short sound) { (void)sound; return 0; }

static void CheckSpawn(int count, bool expected)
{
	ObjectEntryType entry = {0};
	gNumEnemies = count;
	allocations = 0;
	assert(AddEnemy_GBear(&entry) == expected);
	assert(allocations == (expected ? 1 : 0));
	assert(gNumEnemies == count + (expected ? 1 : 0));
}

int main(void)
{
	CheckSpawn(MAX_ENEMIES - 1, true);
	CheckSpawn(MAX_ENEMIES, !PANGEA_ENABLE_ENEMY_LIMITS);
	CheckSpawn(SHRT_MAX + 50, !PANGEA_ENABLE_ENEMY_LIMITS);
	PlayerSaveType snapshot = {0};
	snapshot.numEnemies = SHRT_MAX + 100;
	gNumEnemies = snapshot.numEnemies;
	assert(gNumEnemies == SHRT_MAX + 100);

	gNumEnemies = MAX_ENEMIES + 2;
	allocations = 0;
	ExplodeGummy();
	assert(allocations == (PANGEA_ENABLE_ENEMY_LIMITS ? 1 : 3));
	assert(gNumEnemies == MAX_ENEMIES + 2 + allocations);

	gNumEnemies = MAX_ENEMIES + 3;
	allocations = 0;
	ExplodeGummy();
	assert(allocations == (PANGEA_ENABLE_ENEMY_LIMITS ? 0 : 3));

	allocationWorks = false;
	CheckSpawn(0, false);
	gNumEnemies = 0;
	allocations = 0;
	ExplodeGummy();
	assert(allocations == 0);
	assert(gNumEnemies == 0);
	return 0;
}
