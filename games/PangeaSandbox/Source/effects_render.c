#include "sandbox.h"
#include "effects.h"
#include "game.h"
#include "gl_compat.h"
#include <math.h>
#include <stdlib.h>

typedef struct { int index; float distance; } ParticleOrder;
static int farthest_first(const void* left,const void* right)
{
	const ParticleOrder* a=left; const ParticleOrder* b=right;
	return a->distance>b->distance ? -1 : a->distance<b->distance ? 1 : a->index-b->index;
}

void Sandbox_EffectsDraw(void)
{
	const SandboxParticle* particles=Sandbox_EffectParticles();
	ParticleOrder order[SANDBOX_PARTICLES]; int count=0;
	for (int i=0;i<SANDBOX_PARTICLES;i++)
	{
		if (!particles[i].active) continue;
		PEVector p=particles[i].position;
		float x=p.x-gWorld.camera.x,y=p.y-gWorld.camera.y,z=p.z-gWorld.camera.z;
		order[count++]=(ParticleOrder){i,x*x+y*y+z*z};
	}
	if (!count) return;
	qsort(order,(size_t)count,sizeof(order[0]),farthest_first);
	PEVector forward={gWorld.target.x-gWorld.camera.x,gWorld.target.y-gWorld.camera.y,gWorld.target.z-gWorld.camera.z};
	float length=sqrtf(forward.x*forward.x+forward.y*forward.y+forward.z*forward.z);
	if (length<.0001f) return;
	forward.x/=length; forward.y/=length; forward.z/=length;
	PEVector right={-forward.z,0,forward.x};
	length=sqrtf(right.x*right.x+right.z*right.z);
	if (length<.0001f) right=(PEVector){1,0,0};
	else { right.x/=length; right.z/=length; }
	PEVector up={right.y*forward.z-right.z*forward.y,right.z*forward.x-right.x*forward.z,right.x*forward.y-right.y*forward.x};
	glDisable(GL_LIGHTING); glDisable(GL_TEXTURE_2D); glEnable(GL_BLEND); glDepthMask(GL_FALSE);
	glBegin(GL_TRIANGLES);
	static const int corners[6][2]={{-1,-1},{1,-1},{1,1},{-1,-1},{1,1},{-1,1}};
	for (int i=0;i<count;i++)
	{
		const SandboxParticle* p=&particles[order[i].index];
		glColor4f(p->color.r,p->color.g,p->color.b,p->color.a*(1-p->age/p->lifetime));
		for (int n=0;n<6;n++)
		{
			float x=corners[n][0]*p->size*.5f,y=corners[n][1]*p->size*.5f;
			glVertex3f(p->position.x+right.x*x+up.x*y,p->position.y+right.y*x+up.y*y,p->position.z+right.z*x+up.z*y);
		}
	}
	glEnd(); glDepthMask(GL_TRUE); glEnable(GL_LIGHTING); glDisable(GL_BLEND);
}
