#include "pangea_animation.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

typedef struct { float m[16]; } Matrix;
static bool vector_valid(PEVector v) { return isfinite(v.x) && isfinite(v.y) && isfinite(v.z) && fabsf(v.x)<=1e7f && fabsf(v.y)<=1e7f && fabsf(v.z)<=1e7f; }
static bool pose_valid(PEJointPose p) { return vector_valid(p.translation) && vector_valid(p.rotation) && vector_valid(p.scale); }

void PEAnimation_Dispose(PEAnimation* a)
{
	if (!a) return;
	for (int c=0;c<a->clipCount && c<PE_ANIMATION_CLIPS;c++)
	{
		if (a->clips[c].tracks) for (int b=0;b<a->boneCount && b<PE_ANIMATION_BONES;b++) free(a->clips[c].tracks[b].keys);
		free(a->clips[c].tracks);
		free(a->clips[c].events);
	}
	free(a->joints); free(a->normalJoints); free(a->relativePositions); memset(a,0,sizeof(*a));
}

bool PEAnimation_Validate(const PEAnimation* a,char* error,size_t capacity)
{
	if (!a || a->boneCount<1 || a->boneCount>PE_ANIMATION_BONES || a->clipCount<1 || a->clipCount>PE_ANIMATION_CLIPS ||
		a->vertexCount>PE_ANIMATION_VERTICES || (a->vertexCount && !a->joints)) goto invalid;
	for (int b=0;b<a->boneCount;b++)
	{
		PEVector scale=a->bones[b].bind.scale;
		if (a->bones[b].parent< -1 || a->bones[b].parent>=a->boneCount || !pose_valid(a->bones[b].bind) ||
			fabsf(scale.x)<1e-5f || fabsf(scale.y)<1e-5f || fabsf(scale.z)<1e-5f) goto invalid;
		int parent=b;
		for (int depth=0;parent>=0;depth++) { if (depth>=a->boneCount || parent>=a->boneCount) goto invalid; parent=a->bones[parent].parent; }
	}
	for (int c=0;c<a->clipCount;c++)
	{
		const PEAnimationClip* clip=&a->clips[c];
		if (!isfinite(clip->duration) || clip->duration<=0 || clip->duration>86400 || !clip->tracks) goto invalid;
		if (clip->eventCount<0 || clip->eventCount>PE_ANIMATION_EVENTS || (clip->eventCount && !clip->events)) goto invalid;
		for (int e=0;e<clip->eventCount;e++)
			if (!isfinite(clip->events[e].time) || clip->events[e].time<0 || clip->events[e].time>clip->duration ||
				clip->events[e].type>PE_ANIM_PAUSE || (e && clip->events[e].time<clip->events[e-1].time)) goto invalid;
		for (int b=0;b<a->boneCount;b++)
		{
			const PEAnimationTrack* track=&clip->tracks[b];
			if (track->count<0 || track->count>PE_ANIMATION_KEYS || (track->count && !track->keys)) goto invalid;
			for (int k=0;k<track->count;k++)
			{
				const PEAnimationKey* key=&track->keys[k];
				if (!isfinite(key->time) || key->time<0 || key->time>clip->duration || key->easing<0 || key->easing>3 ||
					(k && key->time<=track->keys[k-1].time) || !pose_valid(key->pose))
				{
					snprintf(error,capacity,"Invalid animation key: clip %d bone %d key %d time %.3f easing %d scale %.3f/%.3f/%.3f",c,b,k,key->time,key->easing,key->pose.scale.x,key->pose.scale.y,key->pose.scale.z);
					return false;
				}
			}
		}
	}
	for (uint32_t i=0;i<a->vertexCount;i++) if (a->joints[i]>=a->boneCount || (a->normalJoints && a->normalJoints[i]>=a->boneCount) ||
		(a->relativePositions && !vector_valid(a->relativePositions[i]))) goto invalid;
	return true;
invalid:
	snprintf(error,capacity,"Animation requires acyclic bones, finite transforms, invertible bind scales, ordered keys, bounded clips and valid joint bindings"); return false;
}

size_t PEAnimation_Memory(const PEAnimation* a)
{
	size_t bytes=sizeof(PEMesh)*PE_MAX_MESHES+(sizeof(PEVertex)+sizeof(uint16_t))*a->vertexCount;
	if (a->normalJoints) bytes+=sizeof(uint16_t)*a->vertexCount;
	if (a->relativePositions) bytes+=sizeof(PEVector)*a->vertexCount;
	for (int c=0;c<a->clipCount;c++)
	{
		bytes+=sizeof(PEAnimationTrack)*a->boneCount;
		bytes+=sizeof(PEAnimationEvent)*a->clips[c].eventCount;
		for (int b=0;b<a->boneCount;b++) bytes+=sizeof(PEAnimationKey)*a->clips[c].tracks[b].count;
	}
	return bytes;
}

static PEVector mix_vector(PEVector a,PEVector b,float t) { return (PEVector){a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t}; }
static PEJointPose mix_pose(PEJointPose a,PEJointPose b,float t)
{
	return (PEJointPose){mix_vector(a.translation,b.translation,t),mix_vector(a.rotation,b.rotation,t),mix_vector(a.scale,b.scale,t)};
}

static PEJointPose sample(const PEAnimationTrack* track,PEJointPose fallback,float time)
{
	if (!track->count) return fallback;
	if (time<=track->keys[0].time) return track->keys[0].pose;
	for (int i=1;i<track->count;i++)
	{
		const PEAnimationKey* a=&track->keys[i-1]; const PEAnimationKey* b=&track->keys[i];
		if (time>b->time) continue;
		float t=(time-a->time)/(b->time-a->time);
		bool out=a->easing==1 || a->easing==3,in=b->easing==1 || b->easing==2;
		if (out && in) t=(1-cosf(t*3.14159265359f))*.5f;
		else if (out) t=1-cosf(t*1.57079632679f);
		else if (in) t=sinf(t*1.57079632679f);
		return mix_pose(a->pose,b->pose,t);
	}
	return track->keys[track->count-1].pose;
}

void PEAnimationPlayer_Init(PEAnimationPlayer* p,const PEAnimation* a)
{
	memset(p,0,sizeof(*p)); p->clip=-1; p->speed=1; p->direction=1;
	for (int i=0;i<a->boneCount;i++) p->pose[i]=a->bones[i].bind;
}

bool PEAnimationPlayer_Validate(const PEAnimationPlayer* p,const PEAnimation* a)
{
	if (p->clip< -1 || p->clip>=a->clipCount || (p->clip<0 && p->playing) || !isfinite(p->time) || p->time<0 ||
		(p->clip>=0 && p->time>a->clips[p->clip].duration) || !isfinite(p->speed) || p->speed<0 || p->speed>100 ||
		!isfinite(p->blendDuration) || p->blendDuration<0 || p->blendDuration>60 || !isfinite(p->blendTime) ||
		p->blendTime<0 || p->blendTime>p->blendDuration) return false;
	if ((p->direction!=1 && p->direction!=-1) || !isfinite(p->marker) || p->marker<0 ||
		!isfinite(p->pause) || p->pause<0 || p->pause>8.5f || p->eventCount<0 || p->eventCount>PE_ANIMATION_EVENT_QUEUE ||
		p->eventCursor<0 || (p->clip>=0 && (p->eventCursor>a->clips[p->clip].eventCount || p->marker>a->clips[p->clip].duration))) return false;
	for (int e=0;e<p->eventCount;e++) if (!isfinite(p->events[e].time) || p->events[e].time<0 || p->events[e].type>PE_ANIM_PAUSE) return false;
	for (int b=0;b<a->boneCount;b++) if (!pose_valid(p->pose[b]) || !pose_valid(p->blendFrom[b])) return false;
	return true;
}

bool PEAnimationPlayer_Play(PEAnimationPlayer* p,const PEAnimation* a,int clip,bool loop,float speed,float blend)
{
	if (clip<0 || clip>=a->clipCount || !isfinite(speed) || speed<0 || speed>100 || !isfinite(blend) || blend<0 || blend>60) return false;
	memcpy(p->blendFrom,p->pose,sizeof(p->pose)); p->clip=clip; p->time=0; p->speed=speed; p->loop=loop;
	p->blendDuration=blend; p->blendTime=0; p->playing=true;
	p->morph=false;
	p->eventCursor=0; p->direction=1; p->marker=0; p->pause=0; p->eventCount=0; p->droppedEvents=0;
	PEAnimationPlayer_Step(p,a,0); return true;
}

void PEAnimationPlayer_SetMorph(PEAnimationPlayer* p,bool morph)
{
	p->morph=morph;
	if (!morph || p->blendDuration<=0) return;
	p->time=0; p->eventCursor=0; p->eventCount=0; p->droppedEvents=0;
	p->pause=0; p->marker=0; p->direction=1; p->playing=true;
}

void PEAnimationPlayer_Step(PEAnimationPlayer* p,const PEAnimation* a,float delta)
{
	if (!p->playing || p->clip<0 || p->clip>=a->clipCount || !isfinite(delta) || delta<0 || delta>86400) return;
	const PEAnimationClip* clip=&a->clips[p->clip];
	float timelineDelta=delta;
	if (p->morph && p->blendTime<p->blendDuration) timelineDelta=fmaxf(0,delta-(p->blendDuration-p->blendTime));
	if (!p->morph || p->blendTime+delta>=p->blendDuration) PEAnimationPlayer_AdvanceEvents(p,clip,timelineDelta);
	p->blendTime=fminf(p->blendTime+delta,p->blendDuration);
	float weight=p->blendDuration>0 ? p->blendTime/p->blendDuration : 1;
	for (int i=0;i<a->boneCount;i++) p->pose[i]=mix_pose(p->blendFrom[i],sample(&clip->tracks[i],a->bones[i].bind,p->time),weight);
}

static Matrix matrix(PEJointPose p)
{
	float cx=cosf(p.rotation.x),sx=sinf(p.rotation.x),cy=cosf(p.rotation.y),sy=sinf(p.rotation.y),cz=cosf(p.rotation.z),sz=sinf(p.rotation.z);
	Matrix m={{cy*cz*p.scale.x,cy*sz*p.scale.x,-sy*p.scale.x,0,
		(sx*sy*cz-cx*sz)*p.scale.y,(sx*sy*sz+cx*cz)*p.scale.y,sx*cy*p.scale.y,0,
		(cx*sy*cz+sx*sz)*p.scale.z,(cx*sy*sz-sx*cz)*p.scale.z,cx*cy*p.scale.z,0,
		p.translation.x,p.translation.y,p.translation.z,1}};
	return m;
}

static Matrix multiply(Matrix a,Matrix b)
{
	Matrix result={{0}};
	for (int c=0;c<4;c++) for (int r=0;r<4;r++) for (int k=0;k<4;k++) result.m[c*4+r]+=a.m[k*4+r]*b.m[c*4+k];
	return result;
}

static Matrix inverse(Matrix m)
{
	Matrix result={{0}};
	float a=m.m[0],b=m.m[4],c=m.m[8],d=m.m[1],e=m.m[5],f=m.m[9],g=m.m[2],h=m.m[6],i=m.m[10];
	float determinant=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);
	result.m[0]=(e*i-f*h)/determinant; result.m[4]=(c*h-b*i)/determinant; result.m[8]=(b*f-c*e)/determinant;
	result.m[1]=(f*g-d*i)/determinant; result.m[5]=(a*i-c*g)/determinant; result.m[9]=(c*d-a*f)/determinant;
	result.m[2]=(d*h-e*g)/determinant; result.m[6]=(b*g-a*h)/determinant; result.m[10]=(a*e-b*d)/determinant;
	for (int r=0;r<3;r++) result.m[12+r]=-(result.m[r]*m.m[12]+result.m[4+r]*m.m[13]+result.m[8+r]*m.m[14]);
	result.m[15]=1; return result;
}

static Matrix world_matrix(const PEAnimation* a,const PEJointPose* poses,int bone)
{
	Matrix result=matrix(poses[bone]);
	for (int parent=a->bones[bone].parent;parent>=0;parent=a->bones[parent].parent) result=multiply(matrix(poses[parent]),result);
	return result;
}

bool PEAnimation_JointMatrix(const PEAnimation* a,const PEAnimationPlayer* p,int bone,float output[16])
{
	if (!a || !p || !output || bone<0 || bone>=a->boneCount || !PEAnimationPlayer_Validate(p,a)) return false;
	Matrix value=world_matrix(a,p->pose,bone);
	for (int i=0;i<16;i++) if (!isfinite(value.m[i])) return false;
	memcpy(output,value.m,sizeof(value.m)); return true;
}

bool PEAnimation_JointMatrixAt(const PEAnimation* a,int clip,float time,int bone,float output[16])
{
	if (!a || !output || clip<0 || clip>=a->clipCount || bone<0 || bone>=a->boneCount || !isfinite(time) || time<0 || time>a->clips[clip].duration) return false;
	PEJointPose poses[PE_ANIMATION_BONES];
	for (int b=0;b<a->boneCount;b++) poses[b]=sample(&a->clips[clip].tracks[b],a->bones[b].bind,time);
	Matrix value=world_matrix(a,poses,bone);
	for (int i=0;i<16;i++) if (!isfinite(value.m[i])) return false;
	memcpy(output,value.m,sizeof(value.m)); return true;
}

static PEVector point(Matrix m,PEVector v)
{
	return (PEVector){m.m[0]*v.x+m.m[4]*v.y+m.m[8]*v.z+m.m[12],m.m[1]*v.x+m.m[5]*v.y+m.m[9]*v.z+m.m[13],m.m[2]*v.x+m.m[6]*v.y+m.m[10]*v.z+m.m[14]};
}

static PEVector normal(Matrix m,PEVector v)
{
	double a=m.m[0],b=m.m[4],c=m.m[8],d=m.m[1],e=m.m[5],f=m.m[9],g=m.m[2],h=m.m[6],i=m.m[10];
	double x=(e*i-f*h)*v.x+(f*g-d*i)*v.y+(d*h-e*g)*v.z,
		y=(c*h-b*i)*v.x+(a*i-c*g)*v.y+(b*g-a*h)*v.z,z=(b*f-c*e)*v.x+(c*d-a*f)*v.y+(a*e-b*d)*v.z;
	double length=sqrt(x*x+y*y+z*z),sign=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g)<0 ? -1 : 1;
	return length>1e-12 ? (PEVector){(float)(sign*x/length),(float)(sign*y/length),(float)(sign*z/length)} : (PEVector){0,1,0};
}

bool PEAnimation_Skin(const PEAnimation* a,const PEAnimationPlayer* p,const PEModel* model,PEMesh* meshes)
{
	uint32_t count=0;
	for (int m=0;m<model->meshCount;m++) count+=model->meshes[m].vertexCount;
	if (count!=a->vertexCount || !a->joints) return false;
	Matrix transforms[PE_ANIMATION_BONES],normalTransforms[PE_ANIMATION_BONES]; PEJointPose bind[PE_ANIMATION_BONES];
	for (int b=0;b<a->boneCount;b++) bind[b]=a->bones[b].bind;
	for (int b=0;b<a->boneCount;b++)
	{
		Matrix posed=world_matrix(a,p->pose,b);
		transforms[b]=a->relativePositions ? posed : multiply(posed,inverse(world_matrix(a,bind,b)));
		normalTransforms[b]=a->relativePositions ? posed : transforms[b];
		for (int i=0;i<16;i++) if (!isfinite(transforms[b].m[i])) return false;
	}
	uint32_t vertex=0;
	for (int m=0;m<model->meshCount;m++) for (uint32_t v=0;v<model->meshes[m].vertexCount;v++,vertex++)
	{
		PEVector source=a->relativePositions ? a->relativePositions[vertex] : model->meshes[m].vertices[v].position;
		PEVector output=point(transforms[a->joints[vertex]],source);
		if (!isfinite(output.x) || !isfinite(output.y) || !isfinite(output.z)) return false;
	}
	vertex=0;
	for (int m=0;m<model->meshCount;m++) for (uint32_t v=0;v<model->meshes[m].vertexCount;v++,vertex++)
	{
		PEVertex source=model->meshes[m].vertices[v];
		PEVector position=a->relativePositions ? a->relativePositions[vertex] : source.position;
		source.position=point(transforms[a->joints[vertex]],position);
		source.normal=normal(normalTransforms[a->normalJoints ? a->normalJoints[vertex] : a->joints[vertex]],source.normal);
		meshes[m].vertices[v]=source;
	}
	return true;
}
