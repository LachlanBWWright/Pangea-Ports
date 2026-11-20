#include "pangea_animation.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static bool near(float a,float b) { return fabsf(a-b)<.0001f; }

int main(void)
{
	PEAnimation a={.boneCount=1,.clipCount=1};
	a.bones[0]=(PEAnimationBone){.parent=-1,.bind={.translation={2,3,4},.scale={2,3,4}}};
	PEAnimationTrack track={0}; PEAnimationEvent events[]={
		{0,PE_ANIM_SOUND,8},{.25f,PE_ANIM_SET_MARKER,0},{.5f,PE_ANIM_SET_FLAG,3},
		{.75f,PE_ANIM_CLEAR_FLAG,3},{1,PE_ANIM_LOOP,0}};
	a.clips[0]=(PEAnimationClip){.duration=2,.tracks=&track,.eventCount=5,.events=events};
	PEAnimationPlayer p; PEAnimationPlayer_Init(&p,&a);
	assert(PEAnimationPlayer_Play(&p,&a,0,true,1,0));
	assert(p.eventCount==1 && p.events[0].value==8);
	PEAnimationPlayer_Step(&p,&a,1.5f);
	assert(near(p.time,.75f) && p.eventCount==8 && p.eventCursor==4);
	PEAnimationEvent output[256]; assert(PEAnimationPlayer_DrainEvents(&p,output,2)==2 && p.eventCount==6);
	assert(output[0].type==PE_ANIM_SOUND && output[1].type==PE_ANIM_SET_MARKER);
	assert(PEAnimationPlayer_DrainEvents(&p,output,256)==6 && p.eventCount==0);
	float matrix[16]; assert(PEAnimation_JointMatrix(&a,&p,0,matrix));
	assert(near(matrix[12],2) && near(matrix[13],3) && near(matrix[14],4) && near(matrix[5],3));
	assert(!PEAnimation_JointMatrix(&a,&p,1,matrix));
	PEAnimationKey key={.time=0,.pose={.translation={7,8,9},.scale={1,1,1}}};
	track.count=1; track.keys=&key;
	float previous=p.time; int previousEvents=p.eventCount;
	assert(PEAnimation_JointMatrixAt(&a,0,.5f,0,matrix) && near(matrix[12],7));
	assert(p.time==previous && p.eventCount==previousEvents);
	track.count=0; track.keys=NULL;
	assert(PEAnimationPlayer_Play(&p,&a,0,false,1,.5f)); PEAnimationPlayer_SetMorph(&p,true);
	PEAnimationPlayer_Step(&p,&a,.25f);
	assert(near(p.time,0) && near(p.blendTime,.25f) && p.eventCursor==0 && p.eventCount==0);
	PEAnimationPlayer_Step(&p,&a,.5f);
	assert(near(p.time,.25f) && near(p.blendTime,.5f) && p.eventCount==2 && p.eventCursor==2);
	PEAnimationEvent pause[]={ {.25f,PE_ANIM_PAUSE,15},{.5f,PE_ANIM_STOP,0} };
	a.clips[0].events=pause; a.clips[0].eventCount=2;
	assert(PEAnimationPlayer_Play(&p,&a,0,false,1,0)); PEAnimationPlayer_Step(&p,&a,.5f);
	assert(near(p.time,.25f) && near(p.pause,.25f));
	PEAnimationPlayer_Step(&p,&a,.5f); assert(!p.playing && near(p.time,.5f));
	PEAnimationEvent zigzag[]={ {.25f,PE_ANIM_SET_MARKER,0},{1,PE_ANIM_ZIGZAG,0} };
	a.clips[0].events=zigzag;
	assert(PEAnimationPlayer_Play(&p,&a,0,false,1,0)); PEAnimationPlayer_Step(&p,&a,1.25f);
	assert(p.direction==-1 && near(p.time,.75f)); PEAnimationPlayer_Step(&p,&a,.75f);
	assert(p.direction==1 && near(p.time,.5f));
	PEAnimationEvent cycle[]={ {0,PE_ANIM_LOOP,0} };
	a.clips[0].events=cycle; a.clips[0].eventCount=1;
	assert(PEAnimationPlayer_Play(&p,&a,0,true,1,0)); assert(!p.playing && p.eventCount==1);
	PEAnimationEvent dense[]={ {0,PE_ANIM_SOUND,1} };
	a.clips[0].events=dense; a.clips[0].duration=.001f;
	assert(PEAnimationPlayer_Play(&p,&a,0,true,100,0)); PEAnimationPlayer_Step(&p,&a,10);
	assert(p.eventCount==256 && p.droppedEvents>0 && !p.playing);
	puts("Animation events: markers, flags, sounds, pause, zigzag, stop, bounded queues and joint matrices passed"); return 0;
}
