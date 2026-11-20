#include "sandbox.h"
#include "game.h"
#include "gl_compat.h"
#include "profiling.h"
#include "terrain_visibility.h"
#include "render_models.h"
#include "effects.h"
#include "attachments.h"
#include "presentation.h"
#include "camera.h"
#include <stddef.h>
#include <stdio.h>
#ifdef __EMSCRIPTEN__
#include <emscripten/html5.h>
#endif

static SDL_GLContext context;

bool Sandbox_RenderInit(char* error,size_t capacity)
{
	InitProfiling();
#ifdef __EMSCRIPTEN__
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_ES);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);
#else
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,1);
#endif
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,24);
	gWorld.window=SDL_CreateWindow("Pangea Sandbox",1100,760,SDL_WINDOW_OPENGL|SDL_WINDOW_RESIZABLE);
	if (gWorld.window) context=SDL_GL_CreateContext(gWorld.window);
	if (!context) { snprintf(error,capacity,"Cannot create renderer: %s",SDL_GetError()); return false; }
#ifndef __EMSCRIPTEN__
	SDL_SetWindowMinimumSize(gWorld.window,420,360);
#endif
	SDL_GL_SetSwapInterval(1);
#ifdef __EMSCRIPTEN__
	COMPAT_GL_Init();
#endif
	glEnable(GL_DEPTH_TEST);
	glEnable(GL_NORMALIZE);
	glEnable(GL_LIGHTING);
	glEnable(GL_LIGHT0);
	glEnable(GL_COLOR_MATERIAL);
	glColorMaterial(GL_FRONT_AND_BACK,GL_AMBIENT_AND_DIFFUSE);
	const GLfloat ambient[]={.3f,.3f,.35f,1},diffuse[]={.9f,.9f,.8f,1};
	glLightfv(GL_LIGHT0,GL_AMBIENT,ambient);
	glLightfv(GL_LIGHT0,GL_DIFFUSE,diffuse);
	glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
	return true;
}

static void draw_box(PEColor color)
{
	static const float points[8][3]={{-.5f,-.5f,-.5f},{.5f,-.5f,-.5f},{.5f,.5f,-.5f},{-.5f,.5f,-.5f},
		{-.5f,-.5f,.5f},{.5f,-.5f,.5f},{.5f,.5f,.5f},{-.5f,.5f,.5f}};
	static const unsigned int indices[]={0,2,1,0,3,2,4,5,6,4,6,7,0,1,5,0,5,4,2,3,7,2,7,6,1,2,6,1,6,5,0,4,7,0,7,3};
	glDisable(GL_TEXTURE_2D);
	if (color.a<1) glEnable(GL_BLEND); else glDisable(GL_BLEND);
	glColor4f(color.r,color.g,color.b,color.a);
	glBegin(GL_TRIANGLES);
	for (int i=0;i<36;i++)
	{
		const float* point=points[indices[i]];
		glNormal3f(point[0],point[1],point[2]); glVertex3f(point[0],point[1],point[2]);
	}
	glEnd();
}

static void release_terrain_mesh(const PEMesh* mesh)
{
	if (!context) return;
	COMPAT_GL_ReleaseCachePtr(mesh->vertices);
	COMPAT_GL_ReleaseCachePtr(mesh->indices);
}

static void draw_terrain(const SandboxView* view,float aspect)
{
	const PETerrain* terrain=&gWorld.terrain;
	if (!terrain->heights) return;
	const PETerrainConfig* c=&terrain->config;
	unsigned int columns=(unsigned int)ceilf(c->sizeX/c->chunkSize),rows=(unsigned int)ceilf(c->sizeZ/c->chunkSize);
	glDisable(GL_TEXTURE_2D); glDisable(GL_BLEND);
	for (unsigned int chunk=0;chunk<columns*rows;chunk++)
	{
		float x0=(chunk%columns)*c->chunkSize,z0=(chunk/columns)*c->chunkSize;
		float x1=fminf(c->sizeX,x0+c->chunkSize),z1=fminf(c->sizeZ,z0+c->chunkSize);
		PEVector center={(x0+x1)*.5f,(terrain->minHeight+terrain->maxHeight)*.5f,(z0+z1)*.5f};
		float dx=x1-x0,dz=z1-z0,dy=terrain->maxHeight-terrain->minHeight;
		float radius=sqrtf(dx*dx+dz*dz+dy*dy)*.5f;
		float cx=center.x-view->camera.x,cy=center.y-view->camera.y,cz=center.z-view->camera.z;
		if (!Sandbox_CameraSphereVisible(view,aspect,center,radius) || sqrtf(cx*cx+cy*cy+cz*cz)-radius>gTerrainCache.config.viewDistance)
		{ gTerrainCache.culled++; continue; }
		dx=center.x-view->camera.x; dz=center.z-view->camera.z;
		float distance=fmaxf(0,sqrtf(dx*dx+dz*dz)-c->chunkSize*.707107f);
		unsigned int cells=Sandbox_TerrainLOD(c->cellsPerChunk,distance,gTerrainCache.config.lodDistance);
		const PEMesh* mesh=Sandbox_TerrainChunk(&gTerrainCache,terrain,chunk,cells,release_terrain_mesh);
		if (mesh) { Sandbox_DrawMesh(mesh,(PEColor){1,1,1,1},false); gTerrainCache.drawn++; }
	}
}

static bool translucent(const SandboxActor* actor)
{
	if (actor->color.a<1) return true;
	if (actor->model<0) return false;
	const PEModel* model=&gWorld.models[actor->model];
	for (int i=0;i<model->materialCount;i++)
		if (model->materials[i].color.a<1 || (model->materials[i].flags&PE_MATERIAL_BLEND) ||
			model->materials[i].blend==PE_BLEND_ADD || model->materials[i].blend==PE_BLEND_MULTIPLY ||
			(model->materials[i].renderFlags&PE_RENDER_NO_DEPTH_WRITE)) return true;
	return false;
}

static float actor_distance(const SandboxActor* actor,PEVector camera)
{
	float x=actor->position.x-camera.x,y=actor->position.y-camera.y,z=actor->position.z-camera.z;
	return x*x+y*y+z*z;
}

static void draw_actor(const SandboxActor* a)
{
	if (a->unlit || !gSandboxEnvironment.lighting) glDisable(GL_LIGHTING); else glEnable(GL_LIGHTING);
	float matrix[16];
	if (!Sandbox_ActorWorldMatrix(a,matrix)) return;
	glPushMatrix(); glTranslatef(a->visualOffset.x,a->visualOffset.y,a->visualOffset.z); glMultMatrixf(matrix);
	if (a->model<0) { glScalef(a->halfExtents.x*2,a->halfExtents.y*2,a->halfExtents.z*2); draw_box(a->color); }
	else Sandbox_DrawModel(&gWorld.models[a->model],a->model,a->group,a);
	glPopMatrix();
}

static void draw_actors(PEVector camera)
{
	const SandboxActor* blended[SANDBOX_ACTORS];
	int count=0;
	for (int i=0;i<SANDBOX_ACTORS;i++)
	{
		const SandboxActor* actor=&gWorld.actors[i];
		if (!actor->active || !actor->enabled || actor->color.a<=0) continue;
		if (!translucent(actor)) { draw_actor(actor); continue; }
		int at=count++;
		while (at>0 && actor_distance(blended[at-1],camera)<actor_distance(actor,camera)) { blended[at]=blended[at-1]; at--; }
		blended[at]=actor;
	}
	glDepthMask(GL_FALSE);
	for (int i=0;i<count;i++) draw_actor(blended[i]);
	glDepthMask(GL_TRUE);
}

static void draw_view(const SandboxView* v,int width,int height,int index)
{
	int x=v->x*width,y=v->y*height,w=v->width*width,h=v->height*height;
	if (w<1 || h<1) return;
	glViewport(x,height-y-h,w,h); glEnable(GL_SCISSOR_TEST);glScissor(x,height-y-h,w,h);
	glClear(GL_DEPTH_BUFFER_BIT);
	glMatrixMode(GL_PROJECTION);glLoadIdentity();
	double top=v->orthographic?v->orthoHeight*.5:tan(v->fov*3.141592653589793/360)*v->nearClip,right=top*(double)w/h;
	if (v->orthographic) glOrtho(-right,right,-top,top,v->nearClip,v->farClip);
	else glFrustum(-right,right,-top,top,v->nearClip,v->farClip);
	PEVector r,u,f;Sandbox_CameraBasis(v,&r,&u,&f);
	float matrix[]={r.x,u.x,-f.x,0,r.y,u.y,-f.y,0,r.z,u.z,-f.z,0,
		-(r.x*v->camera.x+r.y*v->camera.y+r.z*v->camera.z),-(u.x*v->camera.x+u.y*v->camera.y+u.z*v->camera.z),f.x*v->camera.x+f.y*v->camera.y+f.z*v->camera.z,1};
	glMatrixMode(GL_MODELVIEW);glLoadMatrixf(matrix);
	const SandboxEnvironment* e=&gSandboxEnvironment;
	if (e->lighting) glEnable(GL_LIGHTING);else glDisable(GL_LIGHTING);
	glLightfv(GL_LIGHT0,GL_AMBIENT,&e->ambient.r);glLightfv(GL_LIGHT0,GL_DIFFUSE,&e->diffuse.r);
	const GLfloat light[]={e->light.x,e->light.y,e->light.z,0};glLightfv(GL_LIGHT0,GL_POSITION,light);
	if (e->fogEnabled) { glEnable(GL_FOG);glFogi(GL_FOG_MODE,GL_LINEAR);glFogfv(GL_FOG_COLOR,&e->fog.r);glFogf(GL_FOG_START,e->fogStart);glFogf(GL_FOG_END,e->fogEnd); }
	else glDisable(GL_FOG);
	draw_terrain(v,(float)w/h);draw_actors(v->camera);Sandbox_EffectsDraw();
	Sandbox_RenderPresentation(index,w,h);
}

void Sandbox_Render(void)
{
	int width,height;
#ifdef __EMSCRIPTEN__
	double cssWidth=0,cssHeight=0;
	if (emscripten_get_element_css_size("#canvas",&cssWidth,&cssHeight)==EMSCRIPTEN_RESULT_SUCCESS && cssWidth>=1 && cssHeight>=1)
	{
		SDL_GetWindowSize(gWorld.window,&width,&height);
		if (width!=(int)cssWidth || height!=(int)cssHeight) SDL_SetWindowSize(gWorld.window,(int)cssWidth,(int)cssHeight);
	}
#endif
	SDL_GetWindowSizeInPixels(gWorld.window,&width,&height);
	if (!height || !width) return;
	gSandboxViews[0].camera=gWorld.camera;gSandboxViews[0].target=gWorld.target;gSandboxViews[0].fov=gWorld.fov;
	const PEColor clear=gSandboxEnvironment.clear;
	glDisable(GL_SCISSOR_TEST);glViewport(0,0,width,height);glClearColor(clear.r,clear.g,clear.b,clear.a);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
	gTerrainCache.frame++;gTerrainCache.drawn=gTerrainCache.culled=0;
	for (int i=0;i<SANDBOX_VIEWS;i++) if (gSandboxViews[i].enabled && Sandbox_ViewValid(&gSandboxViews[i])) draw_view(&gSandboxViews[i],width,height,i);
	glDisable(GL_SCISSOR_TEST);glDisable(GL_FOG);glViewport(0,0,width,height);
	SDL_SetWindowTitle(gWorld.window,gWorld.title);
	Sandbox_RenderUI(width,height);
	SDL_GL_SwapWindow(gWorld.window);
	ResetProfilingForFrame();
}

void Sandbox_InvalidateTerrain(void)
{
	Sandbox_TerrainCacheReset(&gTerrainCache,release_terrain_mesh);
	if (!gWorld.window) return;
	for (int i=0;i<gWorld.terrain.mesh.meshCount;i++)
	{
		COMPAT_GL_ReleaseCachePtr(gWorld.terrain.mesh.meshes[i].vertices);
		COMPAT_GL_ReleaseCachePtr(gWorld.terrain.mesh.meshes[i].indices);
	}
}

void Sandbox_RenderShutdown(void)
{
	Sandbox_RenderPresentationReset();
	Sandbox_TerrainCacheReset(&gTerrainCache,release_terrain_mesh);
	if (context)
	{
		Sandbox_RenderModelsReset(-1);
		SDL_GL_DestroyContext(context); context=NULL;
	}
	if (gWorld.window) SDL_DestroyWindow(gWorld.window);
	gWorld.window=NULL;
}

void Sandbox_ResetSceneGraphics(void)
{
	Sandbox_RenderPresentationReset();
	Sandbox_TerrainCacheReset(&gTerrainCache,release_terrain_mesh);
	if (!context) return;
	for (int i=0;i<SANDBOX_MODELS;i++)
		Sandbox_ResetModelGraphics(i);
}

void Sandbox_ResetModelGraphics(int i)
{
	if (!context || i<0 || i>=SANDBOX_MODELS) return;
	Sandbox_RenderModelsReset(i);
}
