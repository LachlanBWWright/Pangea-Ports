#include "game.h"
#include <assert.h>

int main(void)
{
	const int base = MODEL_GROUP_LEVEL_BANK_BASE;
	assert(GetBugdomItemModelGroup(45) == base + 6);
	assert(GetBugdomItemModelGroup(49) == base + 6);
	assert(GetBugdomItemModelGroup(17) == base + 4);
	assert(GetBugdomItemModelGroup(18) == base + 4);
	assert(GetBugdomItemModelGroup(33) == base);
	assert(GetBugdomItemModelGroup(34) == base + 2);
	assert(GetBugdomItemModelGroup(50) == base + 8);
	assert(GetBugdomItemModelGroup(63) == base + 10);
	assert(GetBugdomItemModelGroup(62) == base + 6);
	return 0;
}
