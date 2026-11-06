#include "game.h"
#include <assert.h>
#include <setjmp.h>

static jmp_buf constructorReached;

ObjNode* __wrap_MakeEnemySkeleton(Byte kind, short animation, float x, float z, float scale, float rotation, void (*move)(ObjNode*))
{
	(void) kind;
	(void) animation;
	(void) x;
	(void) z;
	(void) scale;
	(void) rotation;
	(void) move;
	longjmp(constructorReached, 1);
}

static void expectAdmission(Boolean (*spawn)(TerrainItemEntryType*, float, float), int kind, int total, int kindCount, Byte flags, bool admitted)
{
	InitEnemyManager();
	gNumEnemies = total;
	gNumEnemyOfKind[kind] = kindCount;
	TerrainItemEntryType item = {0};
	item.parm[3] = flags;
	if (setjmp(constructorReached))
	{
		assert(admitted);
		return;
	}
	assert(!spawn(&item, 0, 0));
	assert(!admitted);
	assert(gNumEnemies == total && gNumEnemyOfKind[kind] == kindCount);
}

int main(void)
{
	_Static_assert(sizeof(gNumEnemyOfKind[0]) == sizeof(int), "Enemy kind counts must not wrap at 127");
	gGamePrefs.kiddieMode = false;
	const struct { Boolean (*spawn)(TerrainItemEntryType*, float, float); int kind; } enemies[] = {
		{AddEnemy_Raptor, ENEMY_KIND_RAPTOR}, {AddEnemy_Brach, ENEMY_KIND_BRACH},
	};
	for (unsigned i = 0; i < sizeof(enemies) / sizeof(enemies[0]); i++)
	{
		expectAdmission(enemies[i].spawn, enemies[i].kind, 0, 0, 0, true);
		expectAdmission(enemies[i].spawn, enemies[i].kind, 200, 0, 0, !PANGEA_ENABLE_ENEMY_LIMITS);
		expectAdmission(enemies[i].spawn, enemies[i].kind, 0, 200, 0, !PANGEA_ENABLE_ENEMY_LIMITS);
		expectAdmission(enemies[i].spawn, enemies[i].kind, 0, 200, 1, true);
		expectAdmission(enemies[i].spawn, enemies[i].kind, 200, 200, 1, !PANGEA_ENABLE_ENEMY_LIMITS);
	}
	gGamePrefs.kiddieMode = true;
	expectAdmission(AddEnemy_Raptor, ENEMY_KIND_RAPTOR, 0, 0, 0, false);
	InitEnemyManager();
	for (int i = 0; i < 40000; i++) { gNumEnemies++; gNumEnemyOfKind[ENEMY_KIND_RAPTOR]++; }
	assert(gNumEnemies == 40000 && gNumEnemyOfKind[ENEMY_KIND_RAPTOR] == 40000);
	return 0;
}
