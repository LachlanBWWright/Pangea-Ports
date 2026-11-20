#include "pangea_animation.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

typedef struct { PEVector* points; uint16_t* indices; uint32_t count,total; } Decomposition;
static unsigned int u16(const unsigned char* p) { return ((unsigned int)p[0]<<8)|p[1]; }
static uint32_t u32(const unsigned char* p) { return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3]; }
static float f32(const unsigned char* p) { uint32_t bits=u32(p); float value; memcpy(&value,&bits,4); return value; }
static PEVector vector(const unsigned char* p) { return (PEVector){f32(p),f32(p+4),f32(p+8)}; }
static bool close_point(PEVector a,PEVector b,float tolerance) { return fabsf(a.x-b.x)<tolerance && fabsf(a.y-b.y)<tolerance && fabsf(a.z-b.z)<tolerance; }

static bool decompose(const PEModel* model,bool normals,float tolerance,Decomposition* d)
{
	for (int m=0;m<model->meshCount;m++)
	{
		if (model->meshes[m].vertexCount>16384-d->total) return false;
		d->total+=model->meshes[m].vertexCount;
	}
	d->points=calloc(d->total,sizeof(PEVector)); d->indices=calloc(d->total,sizeof(uint16_t));
	if (!d->points || !d->indices) return false;
	uint32_t vertex=0;
	for (int m=0;m<model->meshCount;m++) for (uint32_t v=0;v<model->meshes[m].vertexCount;v++,vertex++)
	{
		PEVertex value=model->meshes[m].vertices[v]; PEVector p=normals ? value.normal : value.position;
		if (normals)
		{
			float length=sqrtf(p.x*p.x+p.y*p.y+p.z*p.z);
			if (length>1e-12f) p=(PEVector){p.x/length,p.y/length,p.z/length};
		}
		uint32_t i=0;
		while (i<d->count && !close_point(p,d->points[i],tolerance)) i++;
		if (i==d->count) d->points[d->count++]=p;
		d->indices[vertex]=(uint16_t)i;
	}
	return true;
}

static bool resource(const char* path,const char* type,int id,unsigned char** bytes,size_t* size,size_t minimum,char* error,size_t capacity)
{
	if (!PEResource_Read(path,type,id,bytes,size,error,capacity)) return false;
	if (*size>=minimum) return true;
	free(*bytes); *bytes=NULL;
	snprintf(error,capacity,"Skeleton %.4s %d is truncated",type,id); return false;
}

static bool bones(const char* path,PEAnimation* a,const Decomposition* points,const Decomposition* normals,char* error,size_t capacity)
{
	uint16_t* owners=malloc(points->count*sizeof(uint16_t));
	uint16_t* normalOwners=malloc(normals->count*sizeof(uint16_t));
	if (!owners || !normalOwners) { free(owners); free(normalOwners); return false; }
	for (uint32_t p=0;p<points->count;p++) owners[p]=UINT16_MAX;
	for (uint32_t p=0;p<normals->count;p++) normalOwners[p]=UINT16_MAX;
	bool ok=false,compatibleNormals=true; unsigned char* bytes=NULL; size_t size=0;
	for (int b=0;b<a->boneCount;b++)
	{
		if (!resource(path,"Bone",1000+b,&bytes,&size,52,error,capacity)) goto done;
		uint32_t rawParent=u32(bytes); int parent=rawParent==UINT32_MAX ? -1 : rawParent>INT32_MAX ? -2 : (int)rawParent;
		PEVector absolute=vector(bytes+36);
		unsigned int pointCount=u16(bytes+48),normalCount=u16(bytes+50);
		a->bones[b]=(PEAnimationBone){.parent=parent,.bind={.translation=absolute,.scale={1,1,1}}};
		free(bytes); bytes=NULL;
		if (!resource(path,"BonP",1000+b,&bytes,&size,pointCount*2,error,capacity)) goto done;
		for (unsigned int p=0;p<pointCount;p++)
		{
			unsigned int index=u16(bytes+p*2);
			if (index>=points->count) { snprintf(error,capacity,"Skeleton point index %u exceeds %u points",index,points->count); goto done; }
			owners[index]=(uint16_t)b;
		}
		free(bytes); bytes=NULL;
		if (!resource(path,"BonN",1000+b,&bytes,&size,normalCount*2,error,capacity)) goto done;
		for (unsigned int n=0;n<normalCount;n++)
		{
			unsigned int index=u16(bytes+n*2);
			if (index>=normals->count) compatibleNormals=false;
			else normalOwners[index]=(uint16_t)b;
		}
		free(bytes); bytes=NULL;
	}
	PEVector absolute[PE_ANIMATION_BONES];
	for (int b=0;b<a->boneCount;b++) absolute[b]=a->bones[b].bind.translation;
	for (int b=0;b<a->boneCount;b++)
	{
		int parent=a->bones[b].parent;
		if (parent< -1 || parent>=a->boneCount) goto done;
		if (parent>=0) a->bones[b].bind.translation=(PEVector){absolute[b].x-absolute[parent].x,absolute[b].y-absolute[parent].y,absolute[b].z-absolute[parent].z};
	}
	if (!resource(path,"RelP",1000,&bytes,&size,points->count*12,error,capacity) || size!=points->count*12) goto done;
	a->vertexCount=points->total;
	a->joints=calloc(a->vertexCount,sizeof(uint16_t)); a->normalJoints=calloc(a->vertexCount,sizeof(uint16_t));
	a->relativePositions=calloc(a->vertexCount,sizeof(PEVector));
	if (!a->joints || !a->normalJoints || !a->relativePositions) goto done;
	for (uint32_t v=0;v<a->vertexCount;v++)
	{
		uint16_t p=points->indices[v],n=normals->indices[v];
		if (owners[p]==UINT16_MAX) { snprintf(error,capacity,"Skeleton point %u has no bone binding",p); goto done; }
		a->joints[v]=owners[p]; a->normalJoints[v]=!compatibleNormals || normalOwners[n]==UINT16_MAX ? owners[p] : normalOwners[n];
		a->relativePositions[v]=vector(bytes+p*12);
	}
	ok=true;
done:
	free(bytes); free(owners); free(normalOwners); return ok;
}

static bool clips(const char* path,PEAnimation* a,char* error,size_t capacity)
{
	unsigned char* bytes=NULL; size_t size=0; unsigned int totalKeys=0;
	for (int c=0;c<a->clipCount;c++)
	{
		PEAnimationClip* clip=&a->clips[c];
		snprintf(clip->name,sizeof(clip->name),"animation-%d",c);
		clip->duration=1.f/30;
		if (!resource(path,"AnHd",1000+c,&bytes,&size,36,error,capacity)) goto fail;
		unsigned int nameLength=bytes[0],eventCount=u16(bytes+34);
		if (nameLength>32 || eventCount>PE_ANIMATION_EVENTS) goto fail;
		if (nameLength) { memcpy(clip->name,bytes+1,nameLength); clip->name[nameLength]=0; }
		free(bytes); bytes=NULL;
		if (!resource(path,"Evnt",1000+c,&bytes,&size,eventCount*4,error,capacity)) goto fail;
		clip->eventCount=(int)eventCount;
		if (eventCount) clip->events=calloc(eventCount,sizeof(PEAnimationEvent));
		if (eventCount && !clip->events) goto fail;
		for (unsigned int e=0;e<eventCount;e++)
		{
			const unsigned char* p=bytes+e*4;
			clip->events[e]=(PEAnimationEvent){(int16_t)u16(p)/30.f,p[2],p[3]};
			clip->duration=fmaxf(clip->duration,clip->events[e].time);
		}
		free(bytes); bytes=NULL;
		clip->tracks=calloc(a->boneCount,sizeof(PEAnimationTrack));
		if (!clip->tracks || !resource(path,"NumK",1000+c,&bytes,&size,a->boneCount,error,capacity)) goto fail;
		unsigned char counts[PE_ANIMATION_BONES]; memcpy(counts,bytes,a->boneCount); free(bytes); bytes=NULL;
		for (int b=0;b<a->boneCount;b++)
		{
			PEAnimationTrack* track=&clip->tracks[b]; track->count=counts[b]; totalKeys+=counts[b];
			if (totalKeys>65536) goto fail;
			if (!track->count) continue;
			track->keys=calloc(track->count,sizeof(PEAnimationKey));
			if (!track->keys || !resource(path,"KeyF",1000+c*100+b,&bytes,&size,track->count*44,error,capacity)) goto fail;
			for (int k=0;k<track->count;k++)
			{
				const unsigned char* p=bytes+k*44;
				PEAnimationKey* key=&track->keys[k]; key->time=(int32_t)u32(p)/30.f; key->easing=(int32_t)u32(p+4);
				key->pose=(PEJointPose){vector(p+8),vector(p+20),vector(p+32)};
				clip->duration=fmaxf(clip->duration,key->time);
			}
			free(bytes); bytes=NULL;
			for (int k=1;k<track->count;k++)
			{
				PEAnimationKey key=track->keys[k]; int destination=k;
				while (destination>0 && track->keys[destination-1].time>key.time) { track->keys[destination]=track->keys[destination-1]; destination--; }
				track->keys[destination]=key;
			}
			int count=0;
			for (int k=0;k<track->count;k++)
			{
				if (count && track->keys[k].time==track->keys[count-1].time) track->keys[count-1]=track->keys[k];
				else track->keys[count++]=track->keys[k];
			}
			track->count=count;
		}
	}
	return true;
fail:
	free(bytes); return false;
}

bool PEAnimation_LoadSkeleton(const char* path,const PEModel* model,PEAnimation* output,char* error,size_t capacity)
{
	PEAnimation a={0}; unsigned char* bytes=NULL; size_t size=0;
	Decomposition points={0},normals={0}; bool ok=false;
	if (!path || !model || model->meshCount<1 || !resource(path,"Hedr",1000,&bytes,&size,8,error,capacity)) goto done;
	unsigned int version=u16(bytes); a.clipCount=u16(bytes+2); a.boneCount=u16(bytes+4); free(bytes); bytes=NULL;
	if ((version!=0x110 && version!=0x100) || a.boneCount<1 || a.boneCount>PE_ANIMATION_BONES || a.clipCount<1 || a.clipCount>PE_ANIMATION_CLIPS) goto done;
	if (!resource(path,"RelP",1000,&bytes,&size,12,error,capacity) || size%12) goto done;
	size_t expectedPoints=size/12; free(bytes); bytes=NULL;
	if (!decompose(model,false,.0001f,&points) || !decompose(model,true,.02f,&normals)) goto done;
	if (points.count!=expectedPoints)
	{
		free(points.points); free(points.indices); memset(&points,0,sizeof(points));
		if (!decompose(model,false,.001f,&points) || points.count!=expectedPoints)
		{
			snprintf(error,capacity,"Skeleton reference point count mismatch: model %u, skeleton %zu",points.count,expectedPoints); goto done;
		}
	}
	if (!bones(path,&a,&points,&normals,error,capacity) || !clips(path,&a,error,capacity) || !PEAnimation_Validate(&a,error,capacity)) goto done;
	*output=a; memset(&a,0,sizeof(a)); ok=true;
done:
	free(bytes); free(points.points); free(points.indices); free(normals.points); free(normals.indices); PEAnimation_Dispose(&a);
	if (!ok && capacity && !error[0]) snprintf(error,capacity,"Skeleton is incompatible, exceeds limits, or does not match the reference model");
	return ok;
}
