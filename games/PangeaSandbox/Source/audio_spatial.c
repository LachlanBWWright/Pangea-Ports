#include "audio_spatial.h"
#include <math.h>
#include <string.h>
typedef struct { float position[3],right[3]; bool enabled; } Listener;
static Listener listeners[4];
static bool finite_vector(const float* v)
{ return v && isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]); }
bool Sandbox_SetListener(int slot,const float p[3],const float f[3],const float u[3],bool enabled)
{
 if (slot<0 || slot>=4) return false;
 if (!enabled) { listeners[slot].enabled=false; return true; }
 if (!finite_vector(p) || !finite_vector(f) || !finite_vector(u)) return false;
 float r[3]={ f[1]*u[2]-f[2]*u[1],f[2]*u[0]-f[0]*u[2],f[0]*u[1]-f[1]*u[0] };
 float length=sqrtf(r[0]*r[0]+r[1]*r[1]+r[2]*r[2]);
 if (!isfinite(length) || length<1e-6f) return false;
 Listener* l=&listeners[slot]; memcpy(l->position,p,sizeof(l->position));
 for (int i=0;i<3;i++) l->right[i]=r[i]/length;
 l->enabled=true; return true;
}
void Sandbox_SpatialGains(const float p[3],float minimum,float maximum,float* left,float* right)
{
 float best=-1; *left=0; *right=0;
 for (int i=0;i<4;i++)
 {
  Listener* l=&listeners[i]; if (!l->enabled) continue;
  float d[3]={p[0]-l->position[0],p[1]-l->position[1],p[2]-l->position[2]};
  float length=sqrtf(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]);
  float gain=length<=minimum ? 1 : length>=maximum ? 0 : (maximum-length)/(maximum-minimum);
  if (gain<=best) continue;
  best=gain;
  float pan=length>1e-6f ? (d[0]*l->right[0]+d[1]*l->right[1]+d[2]*l->right[2])/length : 0;
  pan=fmaxf(-1,fminf(1,pan));
  *left=gain*sqrtf(1-fmaxf(0,pan)); *right=gain*sqrtf(1+fminf(0,pan));
 }
}
void Sandbox_ClearListeners(void) { memset(listeners,0,sizeof(listeners)); }
