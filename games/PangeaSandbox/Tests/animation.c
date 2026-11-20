#include "pangea_animation.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool near(float a,float b) { return fabsf(a-b)<.001f; }
static PEJointPose pose(float x,float y,float angle) { return (PEJointPose){.translation={x,y,0},.rotation={0,0,angle},.scale={1,1,1}}; }

static void synthetic(void)
{
	char error[256]={0}; PEAnimation animation={.boneCount=2,.clipCount=2,.vertexCount=3};
	animation.bones[0]=(PEAnimationBone){-1,pose(0,0,0)};
	animation.bones[1]=(PEAnimationBone){0,pose(1,0,0)};
	animation.joints=calloc(3,sizeof(uint16_t)); for (int i=0;i<3;i++) animation.joints[i]=1;
	for (int c=0;c<2;c++)
	{
		PEAnimationClip* clip=&animation.clips[c]; clip->duration=1; clip->tracks=calloc(2,sizeof(PEAnimationTrack));
		clip->tracks[0].count=2; clip->tracks[0].keys=calloc(2,sizeof(PEAnimationKey));
		clip->tracks[0].keys[0]=(PEAnimationKey){.time=0,.pose=pose(0,0,0)};
		clip->tracks[0].keys[1]=(PEAnimationKey){.time=1,.pose=pose(c ? 20 : 10,0,0)};
	}
	assert(PEAnimation_Validate(&animation,error,sizeof(error)));
	PEModel model={0}; assert(PEModel_Init(&model)); PEMesh* mesh=PEModel_AddMesh(&model,3,1); assert(mesh);
	mesh->vertices[0].position=(PEVector){2,0,0}; mesh->vertices[1].position=(PEVector){1,1,0}; mesh->vertices[2].position=(PEVector){1,0,1};
	PEMesh result=*mesh; result.vertices=calloc(3,sizeof(PEVertex));
	PEAnimationPlayer a,b; PEAnimationPlayer_Init(&a,&animation); PEAnimationPlayer_Init(&b,&animation);
	assert(PEAnimationPlayer_Play(&a,&animation,0,true,1,0)); PEAnimationPlayer_Step(&a,&animation,.5f);
	assert(PEAnimation_Skin(&animation,&a,&model,&result)); assert(near(result.vertices[0].position.x,7));
	assert(near(mesh->vertices[0].position.x,2)); assert(near(b.pose[0].translation.x,0));
	PEAnimationPlayer_Step(&a,&animation,.75f); assert(near(a.time,.25f));
	assert(PEAnimationPlayer_Play(&a,&animation,1,false,1,.5f)); PEAnimationPlayer_Step(&a,&animation,.25f);
	assert(near(a.pose[0].translation.x,3.75f));
	PEAnimationPlayer_Step(&a,&animation,2); assert(!a.playing && near(a.time,1) && near(a.pose[0].translation.x,20));
	assert(!PEAnimationPlayer_Play(&a,&animation,-1,true,1,0)); assert(!PEAnimationPlayer_Play(&a,&animation,0,true,NAN,0));
	animation.bones[0].parent=1; assert(!PEAnimation_Validate(&animation,error,sizeof(error))); animation.bones[0].parent=-1;
	animation.bones[1].parent=PE_ANIMATION_BONES; assert(!PEAnimation_Validate(&animation,error,sizeof(error))); animation.bones[1].parent=0;
	animation.clips[0].tracks[0].keys[1].time=0; assert(!PEAnimation_Validate(&animation,error,sizeof(error)));
	animation.clips[0].tracks[0].keys[1].time=1;
	animation.clips[0].tracks[0].keys[1].pose.rotation.z=3.14159265359f/2;
	animation.clips[0].tracks[0].keys[1].pose.translation.x=0;
	assert(PEAnimationPlayer_Play(&a,&animation,0,false,1,0)); PEAnimationPlayer_Step(&a,&animation,1);
	assert(PEAnimation_Skin(&animation,&a,&model,&result));
	assert(near(result.vertices[0].position.x,0) && near(result.vertices[0].position.y,2));
	animation.bones[0].bind=pose(3,4,.7f); animation.bones[0].bind.scale=(PEVector){2,3,4};
	animation.bones[1].bind=pose(1,2,.4f); animation.bones[1].bind.scale=(PEVector){1,2,1};
	PEAnimationPlayer_Init(&b,&animation); assert(PEAnimationPlayer_Validate(&b,&animation));
	assert(PEAnimation_Skin(&animation,&b,&model,&result));
	for (int i=0;i<3;i++)
	{
		assert(near(result.vertices[i].position.x,mesh->vertices[i].position.x));
		assert(near(result.vertices[i].position.y,mesh->vertices[i].position.y));
		assert(near(result.vertices[i].position.z,mesh->vertices[i].position.z));
	}
	b.pose[0].translation.x=NAN; assert(!PEAnimationPlayer_Validate(&b,&animation));
	free(result.vertices); PEModel_Dispose(&model); PEAnimation_Dispose(&animation);
}

static void corpus(const char* modelPath,const char* skeletonPath)
{
	char error[512]={0}; assert(PEAssets_Init(error,sizeof(error)));
	PEModel model={0}; bool loaded=false;
	if (strstr(modelPath,".3dmf")) loaded=PEModel_Load3DMF(modelPath,&model,error,sizeof(error));
	else
	{
		FILE* file=fopen(modelPath,"rb"); assert(file); assert(fseek(file,0,SEEK_END)==0); long size=ftell(file); rewind(file);
		assert(size>0 && size<=PE_MAX_ASSET_BYTES); unsigned char* bytes=malloc(size); assert(bytes);
		assert(fread(bytes,1,size,file)==(size_t)size); fclose(file);
		loaded=PEModel_DecodeBG3D(bytes,size,&model,error,sizeof(error)); free(bytes);
	}
	if (!loaded) fprintf(stderr,"Model failed: %s\n",error);
	assert(loaded);
	PEAnimation animation={0}; bool ok=PEAnimation_LoadSkeleton(skeletonPath,&model,&animation,error,sizeof(error));
	if (!ok) fprintf(stderr,"Skeleton %s failed: %s\n",skeletonPath,error);
	assert(ok); assert(animation.boneCount>0 && animation.clipCount>0);
	PEMesh* meshes=calloc(model.meshCount,sizeof(PEMesh)); assert(meshes);
	for (int m=0;m<model.meshCount;m++) { meshes[m]=model.meshes[m]; meshes[m].vertices=calloc(meshes[m].vertexCount,sizeof(PEVertex)); assert(meshes[m].vertices); }
	PEAnimationPlayer player; PEAnimationPlayer_Init(&player,&animation); bool changed=false;
	for (int c=0;c<animation.clipCount;c++)
	{
		unsigned char *header=NULL,*events=NULL; size_t headerSize=0,eventSize=0;
		assert(PEResource_Read(skeletonPath,"AnHd",1000+c,&header,&headerSize,error,sizeof(error)) && headerSize>=36);
		int count=((int)header[34]<<8)|header[35]; assert(count==animation.clips[c].eventCount);
		assert(PEResource_Read(skeletonPath,"Evnt",1000+c,&events,&eventSize,error,sizeof(error)) && eventSize>=(size_t)count*4);
		for (int e=0;e<count;e++)
		{
			assert(animation.clips[c].events[e].type==events[e*4+2] && animation.clips[c].events[e].value==events[e*4+3]);
			assert(near(animation.clips[c].events[e].time,(((int)events[e*4]<<8)|events[e*4+1])/30.f));
		}
		free(header); free(events);
		assert(PEAnimationPlayer_Play(&player,&animation,c,false,1,.1f));
		for (int frame=0;frame<30;frame++)
		{
			PEAnimationPlayer_Step(&player,&animation,animation.clips[c].duration/30);
			assert(PEAnimation_Skin(&animation,&player,&model,meshes));
			for (int m=0;m<model.meshCount;m++) for (uint32_t v=0;v<meshes[m].vertexCount;v++)
			{
				PEVector point=meshes[m].vertices[v].position,original=model.meshes[m].vertices[v].position;
				assert(isfinite(point.x) && isfinite(point.y) && isfinite(point.z));
				if (!near(point.x,original.x) || !near(point.y,original.y) || !near(point.z,original.z)) changed=true;
			}
		}
	}
	printf("Animated %s: %d bones, %d clips, %u bound vertices, %s\n",skeletonPath,animation.boneCount,animation.clipCount,animation.vertexCount,changed ? "moving" : "static clips");
	for (int m=0;m<model.meshCount;m++) free(meshes[m].vertices);
	free(meshes); PEAnimation_Dispose(&animation); PEModel_Dispose(&model); PEAssets_Shutdown();
}

int main(int argc,char** argv)
{
	synthetic(); if (argc==3) corpus(argv[1],argv[2]); return 0;
}
