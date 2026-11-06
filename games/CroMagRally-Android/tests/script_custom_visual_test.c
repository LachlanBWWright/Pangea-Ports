#include "../Source/Scripting/ScriptBindings.c"
#define MakeNewSkeletonObject NativeMakeNewSkeletonObject
#include "../Source/Skeleton/SkeletonObj.c"
#undef MakeNewSkeletonObject
#include <assert.h>
#include <float.h>

int gNumObjectsInBG3DGroupList[MAX_BG3D_GROUPS];
BG3DFileContainer* gBG3DContainerList[MAX_BG3D_GROUPS];
FSSpec gDataSpec;
static int skeletonAnimationCount = 2;
static int skeletonCalls;
static int displayCalls;
static int collisionCalls;
static int animationCalls;
static float lastMorphSpeed;
static SkeletonDefType skeletonDefinition = {.NumAnims = 2};
static SkeletonObjDataType skeleton = {.skeletonDefinition = &skeletonDefinition};
static ObjNode object = {.Skeleton = &skeleton};

bool PangeaScript_LoadCustomBG3D(FSSpec* spec, int group) { (void)spec; (void)group; return false; }
bool PangeaScript_LoadCustomSkeleton(Byte type, FSSpec* first, FSSpec* second)
{
	(void)type; (void)first; (void)second; return false;
}
void DisposeBG3DContainer(int group) { (void)group; }
OSErr FSMakeFSSpec(short volume, long directory, const char* path, FSSpec* output)
{
	(void)volume; (void)directory; (void)path; (void)output; return fnfErr;
}
OSErr FSpOpenDF(const FSSpec* spec, char permission, short* reference)
{
	(void)spec; (void)permission; (void)reference; return fnfErr;
}
OSErr FSpOpenRF(const FSSpec* spec, char permission, short* reference)
{
	return FSpOpenDF(spec, permission, reference);
}
OSErr GetEOF(short reference, long* size) { (void)reference; (void)size; return fnfErr; }
OSErr FSClose(short reference) { (void)reference; return noErr; }
ObjNode* MakeNewSkeletonObject(NewObjectDefinitionType* definition)
{
	assert(definition->animNum >= 0 && definition->animNum < skeletonAnimationCount);
	assert(definition->coord.x == 10 && definition->coord.y == 20 && definition->coord.z == 30);
	skeletonCalls++;
	return &object;
}
ObjNode* MakeNewDisplayGroupObject(NewObjectDefinitionType* definition)
{
	assert(definition->group == MODEL_GROUP_GLOBAL && definition->type == 1);
	displayCalls++;
	return &object;
}
void SetObjectCollisionBounds(ObjNode* node, short top, short bottom, short left, short right, short front, short back)
{
	assert(node == &object && top == 3 && bottom == -3 && left == -2 && right == 2 && front == 4 && back == -4);
	collisionCalls++;
}
void SetSkeletonAnim(SkeletonObjDataType* data, long animation)
{
	assert(data == &skeleton && animation == 1);
	animationCalls++;
}
void MorphToSkeletonAnim(SkeletonObjDataType* data, long animation, float speed)
{
	SetSkeletonAnim(data, animation);
	lastMorphSpeed = speed;
}

int main(void)
{
	gLoadedSkeletonsList[0] = &skeletonDefinition;
	assert(GetLoadedSkeletonAnimationCount(-1) == 0);
	assert(GetLoadedSkeletonAnimationCount(MAX_SKELETON_TYPES) == 0);
	assert(GetLoadedSkeletonAnimationCount(1) == 0);
	assert(GetLoadedSkeletonAnimationCount(0) == 2);
	PangeaScriptCustomObjectDefinition definition = {.visualKind = PANGEA_SCRIPT_VISUAL_NATIVE_SKELETON,
		.skeletonType = 0, .initialAnimation = 2, .animationSpeed = 0.75f};
	assert(!MakeScriptedVisual(&definition, 10, 20, 30) && skeletonCalls == 0);
	definition.initialAnimation = -1;
	assert(!MakeScriptedVisual(&definition, 10, 20, 30));
	definition.initialAnimation = 1;
	definition.skeletonType = MAX_SKELETON_TYPES;
	assert(!MakeScriptedVisual(&definition, 10, 20, 30));
	definition.skeletonType = 1;
	assert(!MakeScriptedVisual(&definition, 10, 20, 30));
	definition.skeletonType = 0;
	assert(MakeScriptedVisual(&definition, 10, 20, 30) == &object && skeletonCalls == 1);
	assert(skeleton.AnimSpeed == 0.75f);
	snprintf(definition.initialAnimationName, sizeof(definition.initialAnimationName), "%s", "walk");
	assert(!MakeScriptedVisual(&definition, 10, 20, 30));
	definition.animationCount = 1;
	snprintf(definition.animationNames[0], sizeof(definition.animationNames[0]), "%s", "walk");
	definition.animationIndices[0] = 99;
	assert(!MakeScriptedVisual(&definition, 10, 20, 30));
	definition.animationIndices[0] = 1;
	assert(MakeScriptedVisual(&definition, 10, 20, 30) == &object && skeletonCalls == 2);

	definition.visualKind = PANGEA_SCRIPT_VISUAL_NATIVE_DISPLAY_GROUP;
	snprintf(definition.nativeGroup, sizeof(definition.nativeGroup), "%s", "global");
	gNumObjectsInBG3DGroupList[MODEL_GROUP_GLOBAL] = 2;
	definition.modelObject = 2;
	assert(!MakeScriptedVisual(&definition, 10, 20, 30) && displayCalls == 0);
	definition.modelObject = -1;
	assert(!MakeScriptedVisual(&definition, 10, 20, 30));
	definition.modelObject = 1;
	assert(MakeScriptedVisual(&definition, 10, 20, 30) == &object && displayCalls == 1);

	definition.collisionPreset = PANGEA_SCRIPT_COLLISION_TRIGGER_BOX;
	definition.collisionBoundsSet = true;
	definition.collisionWidth = 3;
	definition.collisionHeight = 5;
	definition.collisionDepth = 7;
	assert(ApplyScriptedCollision(&object, &definition) && collisionCalls == 1);
	assert(object.CType == CTYPE_TRIGGER && object.Kind == TRIGTYPE_SCRIPTED);
	assert(object.TriggerSides == ALL_SOLID_SIDES);
	definition.collisionHeight = INFINITY;
	assert(!ApplyScriptedCollision(&object, &definition) && collisionCalls == 1);
	assert(object.CType == CTYPE_TRIGGER);
	definition.collisionHeight = 5;
	definition.collisionWidth = FLT_MAX;
	assert(!ApplyScriptedCollision(&object, &definition) && collisionCalls == 1);
	definition.collisionPreset = PANGEA_SCRIPT_COLLISION_NONE;
	assert(ApplyScriptedCollision(&object, &definition) && collisionCalls == 1);

	assert(!CroMagScript_SetObjectAnimation(&object, 2, 1, 0));
	assert(!CroMagScript_SetObjectAnimation(&object, -1, 1, 0));
	assert(!CroMagScript_SetObjectAnimation(&object, 1, NAN, 0));
	assert(!CroMagScript_SetObjectAnimation(&object, 1, 1, INFINITY));
	assert(!CroMagScript_SetObjectAnimation(&object, 1, 1, nextafterf(0, 1)));
	assert(animationCalls == 0);
	object.ScriptAnimationCompletionSent = true;
	assert(CroMagScript_SetObjectAnimation(&object, 1, 0.5f, 0));
	assert(animationCalls == 1 && skeleton.AnimSpeed == 0.5f && !object.ScriptAnimationCompletionSent);
	assert(CroMagScript_SetObjectAnimation(&object, 1, 1, 0.25f));
	assert(animationCalls == 2 && lastMorphSpeed == 4);
	return 0;
}
