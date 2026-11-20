#include "render_models.h"
#include "render_budget.h"
#include "animation.h"
#include "game.h"
#include "gl_compat.h"
#include <string.h>
#include <math.h>

static GLuint textures[SANDBOX_MODELS][PE_MAX_MATERIALS];
static const PEMaterial* drawMaterial;
static unsigned int drawUV;
static float viewMatrix[16];

static void environment_uv(const PEVertex* vertex,float* u,float* v)
{
	PEVector p=vertex->position,n=vertex->normal;
	float x=viewMatrix[0]*p.x+viewMatrix[4]*p.y+viewMatrix[8]*p.z+viewMatrix[12];
	float y=viewMatrix[1]*p.x+viewMatrix[5]*p.y+viewMatrix[9]*p.z+viewMatrix[13];
	float z=viewMatrix[2]*p.x+viewMatrix[6]*p.y+viewMatrix[10]*p.z+viewMatrix[14];
	float nx=viewMatrix[0]*n.x+viewMatrix[4]*n.y+viewMatrix[8]*n.z;
	float ny=viewMatrix[1]*n.x+viewMatrix[5]*n.y+viewMatrix[9]*n.z;
	float nz=viewMatrix[2]*n.x+viewMatrix[6]*n.y+viewMatrix[10]*n.z;
	float length=sqrtf(x*x+y*y+z*z),normal=sqrtf(nx*nx+ny*ny+nz*nz);
	if (length<1e-6f || normal<1e-6f) { *u=*v=.5f; return; }
	x/=length; y/=length; z/=length; nx/=normal; ny/=normal; nz/=normal;
	float dot=2*(x*nx+y*ny+z*nz);
	x-=dot*nx; y-=dot*ny; z=1+z-dot*nz;
	float denominator=2*sqrtf(x*x+y*y+z*z);
	*u=denominator>1e-6f ? .5f+x/denominator : .5f;
	*v=denominator>1e-6f ? .5f+y/denominator : .5f;
}

size_t Sandbox_RenderCacheGPUBytes(void) { return COMPAT_GL_CacheBytes(); }

static void evict(const SandboxRenderEntry* entry)
{
	if (entry->owner>=SANDBOX_MODELS) return;
	if (entry->texture)
	{
		if (entry->index>=PE_MAX_MATERIALS) return;
		GLuint* texture=&textures[entry->owner][entry->index];
		glDeleteTextures(1,texture); *texture=0;
		return;
	}
	const PEModel* model=&gWorld.models[entry->owner];
	if (entry->index>=(unsigned int)model->meshCount) return;
	COMPAT_GL_ReleaseCachePtr(model->meshes[entry->index].vertices);
	COMPAT_GL_ReleaseCachePtr(model->meshes[entry->index].indices);
}

void Sandbox_RenderModelsReset(int index)
{
	Sandbox_RenderForget(&gRenderBudget,index,evict);
}

void Sandbox_DrawMesh(const PEMesh* mesh,PEColor tint,bool immediate)
{
	if (immediate || tint.r!=1 || tint.g!=1 || tint.b!=1 || tint.a!=1)
	{
		/* Small batches bound the compatibility renderer's scratch VBO and CPU buffer. */
		for (unsigned int start=0;start<mesh->indexCount;start+=12288)
		{
			unsigned int end=start+12288;
			if (end>mesh->indexCount) end=mesh->indexCount;
			glBegin(GL_TRIANGLES);
			for (unsigned int i=start;i<end;i++)
			{
				const PEVertex* v=&mesh->vertices[mesh->indices[i]];
				glColor4f(v->color.r*tint.r,v->color.g*tint.g,v->color.b*tint.b,v->color.a*tint.a);
				glNormal3f(v->normal.x,v->normal.y,v->normal.z);
				float u=drawUV ? v->extraUV[drawUV-1][0] : v->u;
				float value=drawUV ? v->extraUV[drawUV-1][1] : v->v;
				if (drawMaterial)
				{
					if (drawMaterial->renderFlags&PE_RENDER_ENV_SPHERE) environment_uv(v,&u,&value);
					float cosine=cosf(drawMaterial->rotationUV),sine=sinf(drawMaterial->rotationUV);
					float rotated=u*cosine-value*sine; value=u*sine+value*cosine; u=rotated;
					u=u*((drawMaterial->renderFlags&PE_RENDER_UV_SCALE) ? drawMaterial->scaleU : 1)+drawMaterial->offsetU;
					value=value*((drawMaterial->renderFlags&PE_RENDER_UV_SCALE) ? drawMaterial->scaleV : 1)+drawMaterial->offsetV;
				}
				glTexCoord2f(u,value); glVertex3f(v->position.x,v->position.y,v->position.z);
			}
			glEnd();
		}
		return;
	}
	glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_NORMAL_ARRAY);
	glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnableClientState(GL_COLOR_ARRAY);
	glVertexPointer(3,GL_FLOAT,sizeof(PEVertex),&mesh->vertices[0].position);
	glNormalPointer(GL_FLOAT,sizeof(PEVertex),&mesh->vertices[0].normal);
	glTexCoordPointer(2,GL_FLOAT,sizeof(PEVertex),&mesh->vertices[0].u);
	glColorPointer(4,GL_FLOAT,sizeof(PEVertex),&mesh->vertices[0].color);
	glDrawElements(GL_TRIANGLES,mesh->indexCount,GL_UNSIGNED_INT,mesh->indices);
	glDisableClientState(GL_VERTEX_ARRAY); glDisableClientState(GL_NORMAL_ARRAY);
	glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisableClientState(GL_COLOR_ARRAY);
}

static bool bind_texture(const PEMaterial* material,int model,int index)
{
	if (!material || !material->rgba || model<0 || index<0) return false;
	size_t bytes=(size_t)material->width*material->height*4;
	if (!Sandbox_RenderReserve(&gRenderBudget,model,index,true,bytes,evict)) return false;
	GLuint* texture=&textures[model][index];
	if (!*texture)
	{
		glGenTextures(1,texture); glBindTexture(GL_TEXTURE_2D,*texture);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,material->flags&PE_MATERIAL_CLAMP_U ? GL_CLAMP_TO_EDGE : GL_REPEAT);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,material->flags&PE_MATERIAL_CLAMP_V ? GL_CLAMP_TO_EDGE : GL_REPEAT);
		glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,material->width,material->height,0,GL_RGBA,GL_UNSIGNED_BYTE,material->rgba);
	}
	glBindTexture(GL_TEXTURE_2D,*texture);
	glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,material->flags&PE_MATERIAL_CLAMP_U ? GL_CLAMP_TO_EDGE : GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,material->flags&PE_MATERIAL_CLAMP_V ? GL_CLAMP_TO_EDGE : GL_REPEAT);
	return true;
}

bool Sandbox_BindModelTexture(int index,int material)
{
	if (index<0 || index>=gWorld.modelCount || material<0 || material>=gWorld.models[index].materialCount) return false;
	return bind_texture(&gWorld.models[index].materials[material],index,material);
}

void Sandbox_DrawModel(const PEModel* model,int index,int group,const SandboxActor* actor)
{
	PEColor tint=actor ? actor->color : (PEColor){1,1,1,1};
	GLboolean lighting=glIsEnabled(GL_LIGHTING);
	GLboolean depthWrite=GL_TRUE;
	glGetBooleanv(GL_DEPTH_WRITEMASK,&depthWrite);
	glGetFloatv(GL_MODELVIEW_MATRIX,viewMatrix);
	for (int i=0;i<model->meshCount;i++)
	{
		const PEMesh* mesh=&model->meshes[i];
		if (group>=0 && mesh->group!=group) continue;
		const PEMesh* animated=actor ? Sandbox_AnimationMesh(actor,i) : NULL;
		if (animated) mesh=animated;
		unsigned int layers=mesh->layerCount ? mesh->layerCount : 1;
		for (unsigned int layer=0;layer<layers;layer++)
		{
		int materialIndex=mesh->layerCount ? mesh->materials[layer] : mesh->material;
		const PEMaterial* material=materialIndex>=0 ? &model->materials[materialIndex] : NULL;
		PEColor passTint=tint;
		if (material)
		{
			passTint.r*=material->color.r; passTint.g*=material->color.g;
			passTint.b*=material->color.b; passTint.a*=material->color.a;
		}
		bool textured=bind_texture(material,index,materialIndex);
		if (textured) Sandbox_RenderPin(&gRenderBudget,index,materialIndex,true,true);
		drawMaterial=material;
		drawUV=layer<mesh->uvCount ? layer : 0;
		bool transformed=material && (material->offsetU || material->offsetV || material->rotationUV || material->renderFlags&(PE_RENDER_UV_SCALE|PE_RENDER_ENV_SPHERE));
		bool immediate=animated || drawUV || transformed || passTint.r!=1 || passTint.g!=1 || passTint.b!=1 || passTint.a!=1;
		if (!immediate)
		{
			size_t bytes=(size_t)mesh->vertexCount*14*sizeof(float)+(size_t)mesh->indexCount*sizeof(uint32_t);
			immediate=!Sandbox_RenderReserve(&gRenderBudget,index,i,false,bytes,evict);
		}
		if (textured) glEnable(GL_TEXTURE_2D); else glDisable(GL_TEXTURE_2D);
		if (textured) { glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GREATER,material->alphaCutoff); } else glDisable(GL_ALPHA_TEST);
		if (textured || tint.a<1 || (material && (material->color.a<1 || material->flags&PE_MATERIAL_BLEND))) glEnable(GL_BLEND);
		else glDisable(GL_BLEND);
		unsigned int flags=material ? material->renderFlags : 0;
		glDepthMask(depthWrite && !(flags&PE_RENDER_NO_DEPTH_WRITE) && !layer);
		if (flags&PE_RENDER_NO_DEPTH_TEST) glDisable(GL_DEPTH_TEST); else glEnable(GL_DEPTH_TEST);
		if (flags&PE_RENDER_CULL_BACK) { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); } else glDisable(GL_CULL_FACE);
		if (flags&PE_RENDER_UNLIT || !lighting) glDisable(GL_LIGHTING); else glEnable(GL_LIGHTING);
		unsigned int blend=material ? material->blend : PE_BLEND_ALPHA;
		if (layer || blend==PE_BLEND_ADD || blend==PE_BLEND_MULTIPLY) glEnable(GL_BLEND);
		if (blend==PE_BLEND_ADD) glBlendFunc(GL_SRC_ALPHA,GL_ONE);
		else if (blend==PE_BLEND_MULTIPLY || (layer && blend==PE_BLEND_ALPHA)) glBlendFunc(GL_DST_COLOR,GL_ZERO);
		else glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
		if (blend==PE_BLEND_OPAQUE && !layer) glDisable(GL_BLEND);
		glDepthFunc(GL_LEQUAL);
		Sandbox_DrawMesh(mesh,passTint,immediate);
		if (textured) Sandbox_RenderPin(&gRenderBudget,index,materialIndex,true,false);
		}
	}
	drawMaterial=NULL; drawUV=0;
	glDepthMask(depthWrite); glEnable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE);
	glDisable(GL_ALPHA_TEST);
	glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
	if (lighting) glEnable(GL_LIGHTING); else glDisable(GL_LIGHTING);
}
