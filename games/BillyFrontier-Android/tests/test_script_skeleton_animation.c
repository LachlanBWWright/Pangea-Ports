#include "../Source/Skeleton/SkeletonObj.c"
#include "../Source/Skeleton/SkeletonAnim.c"
#include <assert.h>
#include <limits.h>
#include <stdlib.h>

float gFramesPerSecondFrac = 1.0f / 30.0f;
static int markerCalls;

void DoFatalAlert(const char* format, ...)
{
	(void) format;
	abort();
}

uint32_t MyRandomLong(void) { return 0; }

void UpdateJointTransforms(SkeletonObjDataType* skeleton, long jointNum)
{
	(void) skeleton; (void) jointNum;
}

short PlayEffect_Parms3D(short effect, const OGLPoint3D* where, uint32_t rate, float volume)
{
	(void) effect; (void) where; (void) rate; (void) volume;
	abort();
}

void BillyScript_OnAnimationEvent(ObjNode* obj, const PangeaScriptAnimationMarker* markers, int count)
{
	assert(count == 2);
	assert(markers[0].clip == 0 && markers[0].type == ANIMEVENT_TYPE_SETFLAG &&
		markers[0].tick == 1 && markers[0].value == 0);
	assert(markers[1].clip == 0 && markers[1].type == ANIMEVENT_TYPE_STOP && markers[1].tick == 1);
	assert(obj->Flag[0] && obj->Skeleton->AnimHasStopped && obj->Skeleton->AnimEventIndex == 2);
	markerCalls++;
	SetSkeletonAnim(obj->Skeleton, 1);
}

static void testMarkerChangesClip(void)
{
	gDisableAnimSounds = true;
	AnimEventType events[] = {{.time = 1, .type = ANIMEVENT_TYPE_SETFLAG}, {.time = 1, .type = ANIMEVENT_TYPE_STOP}};
	AnimEventType* lists[] = {events, NULL};
	Byte counts[] = {2, 0};
	SkeletonDefType definition = {.NumAnims = 2, .NumAnimEvents = counts, .AnimEventsList = lists};
	SkeletonObjDataType skeleton = {.skeletonDefinition = &definition};
	ObjNode object = {.Skeleton = &skeleton};
	SetSkeletonAnim(&skeleton, 0);
	UpdateSkeletonAnimation(&object);
	assert(markerCalls == 1 && skeleton.AnimNum == 1);
	assert(!skeleton.AnimHasStopped && skeleton.AnimEventIndex == 0 && skeleton.CurrentAnimTime == 0);
}

int main(void)
{
	testMarkerChangesClip();
	SkeletonDefType definition = {.NumAnims = 3};
	assert(!IsSkeletonAnimationValid(-1, 0));
	assert(!IsSkeletonAnimationValid(MAX_SKELETON_TYPES, 0));
	assert(!IsSkeletonAnimationValid(INT_MAX, 0));
	assert(!IsSkeletonAnimationValid(SKELETON_TYPE_BILLY, 0));
	for (int type = 0; type < MAX_SKELETON_TYPES; type++)
	{
		gLoadedSkeletonsList[type] = &definition;
		assert(IsSkeletonAnimationValid(type, 0));
		assert(IsSkeletonAnimationValid(type, 2));
		assert(!IsSkeletonAnimationValid(type, -1));
		assert(!IsSkeletonAnimationValid(type, 3));
		assert(!IsSkeletonAnimationValid(type, INT_MAX));
		definition.NumAnims = 0;
		assert(!IsSkeletonAnimationValid(type, 0));
		definition.NumAnims = 1;
		assert(IsSkeletonAnimationValid(type, 0));
		assert(!IsSkeletonAnimationValid(type, 1));
		definition.NumAnims = 3;
		gLoadedSkeletonsList[type] = NULL;
		assert(!IsSkeletonAnimationValid(type, 0));
	}
	return 0;
}
