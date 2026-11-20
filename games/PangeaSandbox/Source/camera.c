#include "camera.h"
#include <math.h>

SandboxView gSandboxViews[SANDBOX_VIEWS];
SandboxEnvironment gSandboxEnvironment;
static PEVector sub(PEVector a,PEVector b) { return (PEVector){a.x-b.x,a.y-b.y,a.z-b.z}; }
static float dot(PEVector a,PEVector b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
static PEVector cross(PEVector a,PEVector b) { return (PEVector){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
static bool normalize(PEVector* a) { float n=sqrtf(dot(*a,*a)); if (!isfinite(n)||n<.00001f) return false; a->x/=n;a->y/=n;a->z/=n;return true; }
bool Sandbox_CameraBasis(const SandboxView* v,PEVector* right,PEVector* up,PEVector* forward)
{
 *forward=sub(v->target,v->camera); if (!normalize(forward)) return false;
 *right=cross(*forward,v->up); if (!normalize(right)) return false;
 *up=cross(*right,*forward); return normalize(up);
}
bool Sandbox_ViewValid(const SandboxView* v)
{
 const float values[]={v->camera.x,v->camera.y,v->camera.z,v->target.x,v->target.y,v->target.z,v->up.x,v->up.y,v->up.z,v->fov,v->nearClip,v->farClip,v->orthoHeight,v->x,v->y,v->width,v->height};
 for (unsigned i=0;i<sizeof(values)/sizeof(values[0]);i++) if (!isfinite(values[i])) return false;
 PEVector r,u,f;
 return v->fov>=1 && v->fov<=179 && v->nearClip>0 && v->farClip>v->nearClip && v->orthoHeight>0 &&
  v->x>=0 && v->y>=0 && v->width>0 && v->height>0 && v->x+v->width<=1.000001f && v->y+v->height<=1.000001f && Sandbox_CameraBasis(v,&r,&u,&f);
}
bool Sandbox_EnvironmentValid(const SandboxEnvironment* e)
{
 const PEColor colors[]={e->clear,e->ambient,e->diffuse,e->fog};
 for (int i=0;i<4;i++) {
  const float channels[]={colors[i].r,colors[i].g,colors[i].b,colors[i].a};
  for (int j=0;j<4;j++) if (!isfinite(channels[j])||channels[j]<0||channels[j]>1) return false;
 }
 return isfinite(e->light.x)&&isfinite(e->light.y)&&isfinite(e->light.z)&&isfinite(e->fogStart)&&isfinite(e->fogEnd)&&e->fogStart>=0&&e->fogEnd>e->fogStart;
}
void Sandbox_CamerasReset(void)
{
 for (int i=0;i<SANDBOX_VIEWS;i++) gSandboxViews[i]=(SandboxView){.camera={0,100,200},.target={0,0,0},.up={0,1,0},.fov=60,.nearClip=1,.farClip=20000000,.orthoHeight=1000,.width=1,.height=1,.enabled=i==0};
 gSandboxEnvironment=(SandboxEnvironment){.clear={.07f,.1f,.15f,1},.ambient={.3f,.3f,.35f,1},.diffuse={.9f,.9f,.8f,1},.fog={.07f,.1f,.15f,1},.light={-.5f,1,.5f},.fogStart=10000,.fogEnd=100000,.lighting=true};
}
bool Sandbox_CameraProject(const SandboxView* v,float aspect,PEVector point,PEVector* screen)
{
 PEVector r,u,f; if (!Sandbox_ViewValid(v)||!isfinite(aspect)||aspect<=0||!Sandbox_CameraBasis(v,&r,&u,&f)) return false;
 PEVector d=sub(point,v->camera); float depth=dot(d,f);
 if (depth<v->nearClip||depth>v->farClip) return false;
 float half=v->orthographic?v->orthoHeight*.5f:depth*tanf(v->fov*.00872664626f);
 screen->x=.5f+dot(d,r)/(2*half*aspect); screen->y=.5f-dot(d,u)/(2*half); screen->z=depth;
 return isfinite(screen->x)&&isfinite(screen->y);
}
bool Sandbox_CameraRay(const SandboxView* v,float aspect,float x,float y,PEVector* origin,PEVector* direction)
{
 PEVector r,u,f; if (!Sandbox_ViewValid(v)||!isfinite(aspect)||aspect<=0||!isfinite(x)||!isfinite(y)||!Sandbox_CameraBasis(v,&r,&u,&f)) return false;
 float half=v->orthographic?v->orthoHeight*.5f:tanf(v->fov*.00872664626f);
 float dx=(2*x-1)*half*aspect,dy=(1-2*y)*half;
 *origin=v->camera; *direction=f;
 if (v->orthographic) { origin->x+=r.x*dx+u.x*dy; origin->y+=r.y*dx+u.y*dy; origin->z+=r.z*dx+u.z*dy; }
 else { direction->x+=r.x*dx+u.x*dy; direction->y+=r.y*dx+u.y*dy; direction->z+=r.z*dx+u.z*dy; }
 return normalize(direction);
}
bool Sandbox_CameraSphereVisible(const SandboxView* v,float aspect,PEVector center,float radius)
{
 PEVector r,u,f;
 if (!Sandbox_ViewValid(v)||!isfinite(aspect)||aspect<=0||!isfinite(radius)||radius<0||!Sandbox_CameraBasis(v,&r,&u,&f)) return false;
 PEVector delta=sub(center,v->camera);float depth=dot(delta,f);
 if (depth+radius<v->nearClip||depth-radius>v->farClip) return false;
 float x=fabsf(dot(delta,r)),y=fabsf(dot(delta,u));
 if (v->orthographic) return x<=v->orthoHeight*.5f*aspect+radius&&y<=v->orthoHeight*.5f+radius;
 float slope=tanf(v->fov*.00872664626f),horizontal=slope*aspect;
 return x-depth*horizontal<=radius*sqrtf(1+horizontal*horizontal)&&y-depth*slope<=radius*sqrtf(1+slope*slope);
}
