#include "attachments.h"
#include "animation.h"
#include <math.h>
#include <string.h>

typedef struct
{
 PangeaScriptObjectHandle owner,parent;
 int joint;
 bool attached,override;
 PEVector position,rotation,scale;
 PEVector observedPosition,observedRotation;
 float observedScale,matrix[16];
} Transform;
static Transform transforms[SANDBOX_ACTORS];

static bool same(PangeaScriptObjectHandle a,PangeaScriptObjectHandle b) { return a.id==b.id && a.generation==b.generation; }
static bool vectorSame(PEVector a,PEVector b) { return a.x==b.x && a.y==b.y && a.z==b.z; }
static bool valid(PEVector a) { return isfinite(a.x) && isfinite(a.y) && isfinite(a.z); }
static bool finiteMatrix(const float matrix[16])
{
 for (int i=0;i<16;i++) if (!isfinite(matrix[i])) return false;
 return true;
}
static Transform* state(const SandboxActor* actor)
{
 if (!actor || !actor->active) return NULL;
 for (int i=0;i<SANDBOX_ACTORS;i++) if (actor==&gWorld.actors[i])
 {
  Transform* t=&transforms[i];
  if (!same(t->owner,actor->handle)) *t=(Transform){.owner=actor->handle,.joint=-1,.scale={1,1,1},.observedScale=actor->scale};
  return t;
 }
 return NULL;
}
static void multiply(const float a[16],const float b[16],float out[16])
{
 float result[16];
 for (int c=0;c<4;c++) for (int r=0;r<4;r++)
 {
  result[c*4+r]=0;
  for (int k=0;k<4;k++) result[c*4+r]+=a[k*4+r]*b[c*4+k];
 }
 memcpy(out,result,sizeof(result));
}
static void compose(PEVector p,PEVector r,PEVector s,float m[16])
{
 float cx=cosf(r.x),sx=sinf(r.x),cy=cosf(r.y),sy=sinf(r.y),cz=cosf(r.z),sz=sinf(r.z);
 float matrix[16]={cy*cz*s.x,cy*sz*s.x,-sy*s.x,0,
  (sx*sy*cz-cx*sz)*s.y,(sx*sy*sz+cx*cz)*s.y,sx*cy*s.y,0,
  (cx*sy*cz+sx*sz)*s.z,(cx*sy*sz-sx*cz)*s.z,cx*cy*s.z,0,p.x,p.y,p.z,1};
 memcpy(m,matrix,sizeof(matrix));
}
static void observe(Transform* t,const SandboxActor* a)
{
 t->observedPosition=a->position; t->observedRotation=a->rotation; t->observedScale=a->scale;
}
static bool world(const SandboxActor* actor,float out[16],int depth)
{
 Transform* t=state(actor);
 if (!t || depth>=SANDBOX_ACTORS) return false;
 if (!t->attached)
 {
  if (t->override && vectorSame(t->observedPosition,actor->position) && vectorSame(t->observedRotation,actor->rotation) && t->observedScale==actor->scale)
  { memcpy(out,t->matrix,sizeof(t->matrix)); return true; }
  t->override=false;
  if (t->observedScale!=actor->scale) t->scale=(PEVector){1,1,1};
  PEVector s={t->scale.x*actor->scale,t->scale.y*actor->scale,t->scale.z*actor->scale};
  compose(actor->position,actor->rotation,s,out); observe(t,actor); return finiteMatrix(out);
 }
 SandboxActor* parent=Sandbox_Actor(t->parent);
 float parentMatrix[16],local[16];
 if (!parent || !world(parent,parentMatrix,depth+1)) return false;
 if (t->joint>=0)
 {
  float joint[16];
  if (!Sandbox_AnimationJointMatrix(parent,t->joint,joint)) return false;
  multiply(parentMatrix,joint,parentMatrix);
 }
 compose(t->position,t->rotation,t->scale,local); multiply(parentMatrix,local,out);
 if (!finiteMatrix(out)) return false;
 memcpy(t->matrix,out,sizeof(t->matrix)); return true;
}
bool Sandbox_ActorWorldMatrix(const SandboxActor* actor,float output[16]) { return output && world(actor,output,0); }
bool Sandbox_SetTransform(SandboxActor* actor,PEVector position,PEVector rotation,PEVector scale)
{
 Transform* t=state(actor);
 if (!t || !valid(position) || !valid(rotation) || !valid(scale) || scale.x==0 || scale.y==0 || scale.z==0) return false;
 float matrix[16]; compose(position,rotation,scale,matrix);
 if (!finiteMatrix(matrix)) return false;
 if (t->attached) { t->position=position; t->rotation=rotation; t->scale=scale; return true; }
 actor->position=position; actor->rotation=rotation; actor->scale=1;
 t->scale=scale; t->override=false; observe(t,actor); return true;
}
bool Sandbox_Attach(SandboxActor* child,SandboxActor* parent,int joint,PEVector position,PEVector rotation,PEVector scale)
{
 Transform* t=state(child);
 if (!t || !state(parent) || joint< -1 || child==parent || !valid(position) || !valid(rotation) || !valid(scale) || scale.x==0 || scale.y==0 || scale.z==0) return false;
 SandboxActor* ancestor=parent;
 for (int i=0;ancestor && i<SANDBOX_ACTORS;i++)
 {
  if (ancestor==child) return false;
  Transform* a=state(ancestor); ancestor=a && a->attached ? Sandbox_Actor(a->parent) : NULL;
  if (i==SANDBOX_ACTORS-1 && ancestor) return false;
 }
 float matrix[16],local[16],jointMatrix[16];
 if (!world(parent,matrix,0)) return false;
 if (joint>=0)
 {
  if (!Sandbox_AnimationJointMatrix(parent,joint,jointMatrix)) return false;
  multiply(matrix,jointMatrix,matrix);
 }
 compose(position,rotation,scale,local); multiply(matrix,local,matrix);
 if (!finiteMatrix(matrix)) return false;
 t->parent=parent->handle; t->joint=joint; t->attached=true; t->override=false;
 t->position=position; t->rotation=rotation; t->scale=scale;
 Sandbox_UpdateAttachments(); return true;
}
bool Sandbox_Detach(SandboxActor* actor)
{
 Transform* t=state(actor); float matrix[16];
 if (!t) return false;
 if (!t->attached) return true;
 bool ok=world(actor,matrix,0);
 if (!ok) memcpy(matrix,t->matrix,sizeof(matrix));
 t->attached=false; t->override=true;
 actor->position=(PEVector){matrix[12],matrix[13],matrix[14]};
 memcpy(t->matrix,matrix,sizeof(matrix)); observe(t,actor); return true;
}
bool Sandbox_IsAttached(const SandboxActor* actor) { Transform* t=state(actor); return t && t->attached; }
void Sandbox_UpdateAttachments(void)
{
 for (int i=0;i<SANDBOX_ACTORS;i++)
 {
  SandboxActor* a=&gWorld.actors[i]; Transform* t=state(a);
  if (!t || !t->attached) continue;
  float matrix[16];
  if (!world(a,matrix,0)) { Sandbox_Detach(a); continue; }
  a->position=(PEVector){matrix[12],matrix[13],matrix[14]};
 }
}
void Sandbox_ForgetAttachments(SandboxActor* actor)
{
 for (int i=0;i<SANDBOX_ACTORS;i++)
 {
  SandboxActor* child=&gWorld.actors[i]; Transform* t=state(child);
  if (t && t->attached && same(t->parent,actor->handle)) Sandbox_Detach(child);
 }
 Transform* t=state(actor); if (t) memset(t,0,sizeof(*t));
}
void Sandbox_ClearAttachments(void) { memset(transforms,0,sizeof(transforms)); }
bool Sandbox_CaptureTransform(const SandboxActor* actor,SandboxTransformState* output)
{
 Transform* t=state(actor); float matrix[16];
 if (!t || !output || !world(actor,matrix,0)) return false;
 *output=(SandboxTransformState){.attached=t->attached,.worldOverride=t->override,.joint=t->joint,
  .parent=t->parent,.position=t->position,.rotation=t->rotation,.scale=t->scale};
 memcpy(output->matrix,matrix,sizeof(matrix)); return true;
}
bool Sandbox_RestoreTransform(SandboxActor* actor,const SandboxTransformState* input)
{
 Transform* t=state(actor);
 if (!t || !input || !valid(input->position) || !valid(input->rotation) || !valid(input->scale) ||
  input->scale.x==0 || input->scale.y==0 || input->scale.z==0 || !finiteMatrix(input->matrix) ||
  input->matrix[3]!=0 || input->matrix[7]!=0 || input->matrix[11]!=0 || input->matrix[15]!=1) return false;
 if (input->attached)
 {
  SandboxActor* parent=Sandbox_Actor(input->parent);
  return parent && Sandbox_Attach(actor,parent,input->joint,input->position,input->rotation,input->scale);
 }
 t->attached=false; t->override=input->worldOverride; t->joint=-1;
 t->position=input->position; t->rotation=input->rotation; t->scale=input->scale;
 memcpy(t->matrix,input->matrix,sizeof(t->matrix)); observe(t,actor); return true;
}
