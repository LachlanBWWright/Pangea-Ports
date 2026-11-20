#include "pangea_animation.h"
#include <math.h>
#include <string.h>

static int cursor_at(const PEAnimationClip* clip,float time)
{
	int cursor=0;
	while (cursor<clip->eventCount && clip->events[cursor].time<time) cursor++;
	return cursor;
}

static void emit(PEAnimationPlayer* player,PEAnimationEvent event)
{
	if (player->eventCount<PE_ANIMATION_EVENT_QUEUE) player->events[player->eventCount++]=event;
	else if (player->droppedEvents<UINT32_MAX) player->droppedEvents++;
}

static void event(PEAnimationPlayer* p,const PEAnimationClip* clip,PEAnimationEvent value)
{
	emit(p,value);
	switch (value.type)
	{
		case PE_ANIM_STOP: p->playing=false; break;
		case PE_ANIM_SET_MARKER: p->marker=value.time; break;
		case PE_ANIM_LOOP:
		case PE_ANIM_GOTO_MARKER:
			if (value.time<=p->marker) { p->playing=false; break; }
			p->time=p->marker; p->eventCursor=cursor_at(clip,p->marker); break;
		case PE_ANIM_ZIGZAG:
			if (value.time<=p->marker) { p->playing=false; break; }
			p->direction=-1; break;
		case PE_ANIM_PAUSE: p->pause=value.value/30.f; break;
		default: break;
	}
}

void PEAnimationPlayer_AdvanceEvents(PEAnimationPlayer* p,const PEAnimationClip* clip,float delta)
{
	float remaining=delta;
	/* A bounded work budget prevents malicious zero-time event cycles from stalling the host. */
	for (int work=0;work<4096 && p->playing;work++)
	{
		if (p->pause>0)
		{
			float spent=fminf(remaining,p->pause); p->pause-=spent; remaining-=spent;
			if (p->pause>0 || remaining<=0) return;
		}
		if (p->direction<0)
		{
			float distance=p->time-p->marker;
			if (p->speed<=0 || remaining*p->speed<distance) { p->time-=remaining*p->speed; return; }
			remaining-=distance/p->speed; p->time=p->marker; p->direction=1;
			p->eventCursor=cursor_at(clip,p->marker);
		}
		if (p->eventCursor<clip->eventCount)
		{
			PEAnimationEvent value=clip->events[p->eventCursor];
			float distance=fmaxf(0,value.time-p->time);
			if (distance>remaining*p->speed) { p->time+=remaining*p->speed; return; }
			if (distance>0 && p->speed<=0) return;
			if (distance>0) remaining-=distance/p->speed;
			p->time=value.time; p->eventCursor++; event(p,clip,value); continue;
		}
		float distance=clip->duration-p->time;
		if (p->speed<=0 || remaining*p->speed<distance) { p->time+=remaining*p->speed; return; }
		remaining-=distance/p->speed; p->time=clip->duration;
		if (!p->loop) { p->playing=false; return; }
		p->time=0; p->marker=0; p->eventCursor=0;
		if (remaining<=0) return;
	}
	if (p->playing) { p->playing=false; if (p->droppedEvents<UINT32_MAX) p->droppedEvents++; }
}

int PEAnimationPlayer_DrainEvents(PEAnimationPlayer* p,PEAnimationEvent* output,int capacity)
{
	if (!p || !output || capacity<1) return 0;
	int count=p->eventCount<capacity ? p->eventCount : capacity;
	memcpy(output,p->events,sizeof(*output)*count); p->eventCount-=count;
	memmove(p->events,p->events+count,sizeof(*output)*p->eventCount); return count;
}
