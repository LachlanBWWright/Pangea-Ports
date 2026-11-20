#include "attachments.h"
#include <assert.h>
#include <math.h>
#include <string.h>

SandboxSession gSession;
SandboxActor* Sandbox_Actor(PangeaScriptObjectHandle handle)
{
 for (int i=0;i<SANDBOX_ACTORS;i++)
 {
  SandboxActor* a=&gWorld.actors[i];
  if (a->active && a->handle.id==handle.id && a->handle.generation==handle.generation) return a;
 }
 return NULL;
}
bool Sandbox_AnimationJointMatrix(const SandboxActor* actor,int joint,float output[16])
{
 if (!actor || joint!=0) return false;
 const float matrix[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,3,0,1};
 memcpy(output,matrix,sizeof(matrix)); return true;
}
static bool near(float a,float b) { return fabsf(a-b)<.0001f; }
static SandboxActor* actor(int slot)
{
 SandboxActor* a=&gWorld.actors[slot];
 *a=(SandboxActor){.active=true,.scale=1,.handle={slot+1,1}};
 return a;
}
int main(void)
{
 SandboxActor* a=actor(0); SandboxActor* b=actor(1); SandboxActor* c=actor(2);
 const PEVector zero={0},one={1,1,1}; float matrix[16];
 assert(Sandbox_SetTransform(a,(PEVector){10,0,0},(PEVector){0,0,1.57079632679f},(PEVector){2,3,4}));
 assert(Sandbox_Attach(b,a,-1,(PEVector){1,0,0},zero,one));
 assert(Sandbox_ActorWorldMatrix(b,matrix)); assert(near(matrix[12],10) && near(matrix[13],2));
 assert(Sandbox_Attach(c,b,-1,(PEVector){0,1,0},zero,one));
 assert(Sandbox_ActorWorldMatrix(c,matrix)); assert(near(matrix[12],7) && near(matrix[13],2));
 assert(!Sandbox_Attach(a,c,-1,zero,zero,one));
 assert(!Sandbox_Attach(a,a,-1,zero,zero,one));
 assert(!Sandbox_Attach(c,a,2,zero,zero,one));
 assert(Sandbox_Attach(c,a,0,zero,zero,one));
 assert(Sandbox_ActorWorldMatrix(c,matrix)); assert(near(matrix[12],1) && near(matrix[13],0));
 assert(Sandbox_Detach(c)); float detached[16]; memcpy(detached,matrix,sizeof(matrix));
 a->position.x=20;
 assert(Sandbox_ActorWorldMatrix(c,matrix));
 for (int i=0;i<16;i++) assert(near(matrix[i],detached[i]));
 assert(Sandbox_Attach(c,b,-1,(PEVector){0,1,0},zero,one));
 Sandbox_ForgetAttachments(b); b->active=false;
 assert(!Sandbox_IsAttached(c)); assert(Sandbox_ActorWorldMatrix(c,matrix));
 assert(near(matrix[12],17) && near(matrix[13],2));
 b=actor(1); b->handle.generation=2;
 assert(!Sandbox_IsAttached(b)); assert(Sandbox_ActorWorldMatrix(c,matrix)); assert(near(matrix[12],17));
 assert(Sandbox_Attach(c,b,-1,zero,zero,one));
 b->active=false; Sandbox_UpdateAttachments(); assert(!Sandbox_IsAttached(c));
 assert(!Sandbox_SetTransform(a,zero,zero,(PEVector){0,1,1}));
 assert(!Sandbox_SetTransform(a,(PEVector){NAN,0,0},zero,one));
 SandboxTransformState saved;
 assert(Sandbox_CaptureTransform(a,&saved));
 assert(Sandbox_SetTransform(a,a->position,a->rotation,one));
 assert(Sandbox_RestoreTransform(a,&saved));
 assert(Sandbox_ActorWorldMatrix(a,matrix)); assert(near(matrix[1],2) && near(matrix[4],-3));
 assert(Sandbox_Attach(c,a,0,zero,zero,one));
 assert(Sandbox_CaptureTransform(c,&saved)); assert(Sandbox_Detach(c));
 assert(Sandbox_RestoreTransform(c,&saved)); assert(Sandbox_IsAttached(c));
 saved.matrix[0]=NAN; assert(!Sandbox_RestoreTransform(c,&saved));
 Sandbox_ClearAttachments(); assert(!Sandbox_IsAttached(a));
 return 0;
}
