#include "game.h"
#include <assert.h>
#include <setjmp.h>

static jmp_buf constructorReached;

ObjNode* __wrap_MakeEnemySkeleton(Byte kind, float x, float z)
{
	(void) kind;
	(void) x;
	(void) z;
	longjmp(constructorReached, 1);
}

static void expectAdmission(Boolean (*spawn)(TerrainItemEntryType*, long, long), int kind, int total, int kindCount, Byte flags, bool admitted)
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
	_Static_assert(sizeof(gNumEnemies) == sizeof(int), "Enemy totals must not wrap at short range");
	_Static_assert(sizeof(gNumEnemyOfKind[0]) == sizeof(int), "Enemy kind counts must not wrap at 127");
	const struct { Boolean (*spawn)(TerrainItemEntryType*, long, long); int kind; } enemies[] = {
		{AddEnemy_Rex, ENEMY_KIND_REX}, {AddEnemy_Ptera, ENEMY_KIND_PTERA},
		{AddEnemy_Stego, ENEMY_KIND_STEGO}, {AddEnemy_Tricer, ENEMY_KIND_TRICER},
		{AddEnemy_Spitter, ENEMY_KIND_SPITTER},
	};
	for (int pro = 0; pro <= 1; pro++)
	{
		SetProModeSettings(pro);
		for (unsigned i = 0; i < sizeof(enemies) / sizeof(enemies[0]); i++)
		{
			expectAdmission(enemies[i].spawn, enemies[i].kind, 0, 0, 0, true);
			expectAdmission(enemies[i].spawn, enemies[i].kind, 200, 0, 0, !PANGEA_ENABLE_ENEMY_LIMITS);
			expectAdmission(enemies[i].spawn, enemies[i].kind, 0, 200, 0, !PANGEA_ENABLE_ENEMY_LIMITS);
			expectAdmission(enemies[i].spawn, enemies[i].kind, 0, 200, 1, true);
			expectAdmission(enemies[i].spawn, enemies[i].kind, 200, 200, 1, !PANGEA_ENABLE_ENEMY_LIMITS);
		}
	}
	InitEnemyManager();
	for (int i = 0; i < 40000; i++) { gNumEnemies++; gNumEnemyOfKind[ENEMY_KIND_REX]++; }
	assert(gNumEnemies == 40000 && gNumEnemyOfKind[ENEMY_KIND_REX] == 40000);
	return 0;
}
