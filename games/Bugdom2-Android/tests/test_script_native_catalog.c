#include <assert.h>
#include "../Source/Scripting/ScriptBindings.c"

int main(void)
{
	const PangeaScriptNativeItem* gnome = NULL;
	for (size_t i = 0; i < sizeof(kNativeItems) / sizeof(kNativeItems[0]); i++)
		if (strcmp(kNativeItems[i].id, "bugdom2.gnome") == 0)
			gnome = &kNativeItems[i];
	assert(gnome != NULL);
	assert(gnome->nativeType == 4);
	assert(strcmp(gnome->category, "enemy") == 0);
	return 0;
}
