#include "camera.h"
#include <assert.h>
#include <math.h>

static void close_to(float actual,float expected) { assert(fabsf(actual-expected)<.0002f); }
int main(void)
{
 Sandbox_CamerasReset();
 assert(gSandboxViews[0].enabled&&!gSandboxViews[1].enabled);
 SandboxView v=gSandboxViews[0];v.camera=(PEVector){0,0,0};v.target=(PEVector){0,0,-1};v.up=(PEVector){1,0,0};
 PEVector r,u,f,screen,origin,direction;
 assert(Sandbox_CameraBasis(&v,&r,&u,&f));close_to(u.x,1);close_to(r.y,-1);
 assert(Sandbox_CameraProject(&v,2,(PEVector){0,0,-10},&screen));close_to(screen.x,.5f);close_to(screen.y,.5f);
 assert(Sandbox_CameraRay(&v,2,.75f,.2f,&origin,&direction));
 PEVector point={direction.x*100,direction.y*100,direction.z*100};
 assert(Sandbox_CameraProject(&v,2,point,&screen));close_to(screen.x,.75f);close_to(screen.y,.2f);
 assert(!Sandbox_CameraProject(&v,2,(PEVector){0,0,10},&screen));
 assert(Sandbox_CameraSphereVisible(&v,2,(PEVector){0,0,-10},1));
 assert(!Sandbox_CameraSphereVisible(&v,2,(PEVector){0,100,-10},1));
 assert(!Sandbox_CameraSphereVisible(&v,2,(PEVector){0,0,10},1));
 v.target=(PEVector){0,1,0};v.up=(PEVector){0,0,1};assert(Sandbox_ViewValid(&v));
 assert(Sandbox_CameraRay(&v,1,.5f,.5f,&origin,&direction));close_to(direction.y,1);
 v.orthographic=true;v.orthoHeight=40;
 assert(Sandbox_CameraRay(&v,2,.75f,.25f,&origin,&direction));
 point=(PEVector){origin.x+direction.x*10,origin.y+direction.y*10,origin.z+direction.z*10};
 assert(Sandbox_CameraProject(&v,2,point,&screen));close_to(screen.x,.75f);close_to(screen.y,.25f);
 assert(Sandbox_CameraSphereVisible(&v,2,point,1));
 assert(!Sandbox_CameraSphereVisible(&v,2,(PEVector){1000,10,0},1));
 v.nearClip=20;assert(!Sandbox_CameraProject(&v,2,point,&screen));
 v.nearClip=1;v.x=.5f;v.width=.5f;assert(Sandbox_ViewValid(&v));v.width=.6f;assert(!Sandbox_ViewValid(&v));
 v.width=.5f;v.up=v.target;assert(!Sandbox_ViewValid(&v));
 v.up=(PEVector){0,0,1};v.farClip=NAN;assert(!Sandbox_ViewValid(&v));
 return 0;
}
