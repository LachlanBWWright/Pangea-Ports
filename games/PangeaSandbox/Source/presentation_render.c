#include "sandbox.h"
#include "presentation.h"
#include "camera.h"
#include "game.h"
#include "gl_compat.h"
#include <math.h>

static GLuint textures[SANDBOX_IMAGES];
static unsigned int versions[SANDBOX_IMAGES];

static void enable(GLenum capability,GLboolean enabled)
{
	if (enabled) glEnable(capability); else glDisable(capability);
}

void Sandbox_RenderPresentationReset(void)
{
	if (gWorld.window) for (int i=0;i<SANDBOX_IMAGES;i++) if (textures[i]) glDeleteTextures(1,&textures[i]);
	for (int i=0;i<SANDBOX_IMAGES;i++) { textures[i]=0; versions[i]=0; }
}

static bool texture(SandboxImageHandle handle)
{
	const PEMaterial* image=Sandbox_Image(handle);
	if (!image) { glDisable(GL_TEXTURE_2D); return false; }
	GLuint* name=&textures[handle.slot];
	if (*name && versions[handle.slot]!=handle.generation) { glDeleteTextures(1,name); *name=0; }
	if (!*name)
	{
		glGenTextures(1,name); glBindTexture(GL_TEXTURE_2D,*name);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,image->width,image->height,0,GL_RGBA,GL_UNSIGNED_BYTE,image->rgba);
		versions[handle.slot]=handle.generation;
	}
	glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D,*name); return true;
}

static void flags(const SandboxPresentationNode* node)
{
	if (node->depthTest) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
	glDepthMask(node->depthWrite ? GL_TRUE : GL_FALSE);
	if (node->blend==3) glDisable(GL_BLEND);
	else
	{
		glEnable(GL_BLEND);
		glBlendFunc(node->blend==2 ? GL_DST_COLOR : GL_SRC_ALPHA,node->blend==1 ? GL_ONE : node->blend==2 ? GL_ZERO : GL_ONE_MINUS_SRC_ALPHA);
	}
	glColor4f(node->color.r,node->color.g,node->color.b,node->color.a);
}

static void vertices(float x,float y,float width,float height,float u,float v,float uvWidth,float uvHeight)
{
	glTexCoord2f(u,v); glVertex2f(x,y);
	glTexCoord2f(u+uvWidth,v); glVertex2f(x+width,y);
	glTexCoord2f(u+uvWidth,v+uvHeight); glVertex2f(x+width,y+height);
	glTexCoord2f(u,v); glVertex2f(x,y);
	glTexCoord2f(u+uvWidth,v+uvHeight); glVertex2f(x+width,y+height);
	glTexCoord2f(u,v+uvHeight); glVertex2f(x,y+height);
}

static void quad(float x,float y,float width,float height,float u,float v,float uvWidth,float uvHeight)
{
	glBegin(GL_TRIANGLES); vertices(x,y,width,height,u,v,uvWidth,uvHeight); glEnd();
}

static const char* line(const SandboxFont* font,const char* text,float wrap,float* width)
{
	const char* cursor=text; float x=0; unsigned int previous=0;
	while (*cursor)
	{
		const char* before=cursor; unsigned int point;
		if (!Sandbox_UTF8(&cursor,&point)) break;
		if (point=='\n') { *width=x; return cursor; }
		const SandboxGlyph* glyph=Sandbox_FontGlyph(font,point);
		float advance=glyph ? glyph->advance+Sandbox_FontKerning(font,previous,point) : font->lineHeight*.5f;
		if (wrap>0 && x>0 && x+advance>wrap) { *width=x; return before; }
		x+=advance; previous=point;
	}
	*width=x; return cursor;
}

static void text(const SandboxPresentationNode* node)
{
	const SandboxFont* font=Sandbox_Font(node->font);
	if (!font || !texture(font->image)) return;
	const PEMaterial* image=Sandbox_Image(font->image);
	const char* start=node->text; float y=0;
	glBegin(GL_TRIANGLES);
	while (*start)
	{
		float width=0; const char* end=line(font,start,node->wrapWidth,&width);
		float box=node->wrapWidth>0 ? node->wrapWidth : node->width;
		float x=node->align==1 ? (box-width)*.5f : node->align==2 ? box-width : 0;
		const char* cursor=start; unsigned int previous=0;
		while (cursor<end)
		{
			unsigned int point; if (!Sandbox_UTF8(&cursor,&point) || point=='\n') break;
			const SandboxGlyph* glyph=Sandbox_FontGlyph(font,point);
			if (glyph)
			{
				x+=Sandbox_FontKerning(font,previous,point);
				vertices(x+glyph->offsetX,y+glyph->offsetY,glyph->width,glyph->height,glyph->x/image->width,glyph->y/image->height,glyph->width/image->width,glyph->height/image->height);
				x+=glyph->advance;
			}
			else x+=font->lineHeight*.5f;
			previous=point;
		}
		if (end==start) break;
		start=end; y+=font->lineHeight;
	}
	glEnd();
}

static void screen(const SandboxPresentationNode* node)
{
	flags(node); glPushMatrix();
	glTranslatef(node->anchorX*gSandboxPresentation.referenceWidth+node->x,node->anchorY*gSandboxPresentation.referenceHeight+node->y,node->z);
	glRotatef(node->rotation*57.29577951308232f,0,0,1); glScalef(node->scale,node->scale,1);
	glTranslatef(-node->pivotX*node->width,-node->pivotY*node->height,0);
	if (node->type==1) text(node);
	else
	{
		if (node->type==2) glDisable(GL_TEXTURE_2D);
		if (node->type==2 || texture(node->image)) quad(0,0,node->width,node->height,node->u,node->v,node->uvWidth,node->uvHeight);
	}
	glPopMatrix();
}

static void billboard(const SandboxPresentationNode* node,int view)
{
	PEVector right,up,forward;
	if (!Sandbox_CameraBasis(&gSandboxViews[view],&right,&up,&forward) || !texture(node->image)) return;
	float cosine=cosf(node->rotation),sine=sinf(node->rotation);
	PEVector r={right.x*cosine+up.x*sine,right.y*cosine+up.y*sine,right.z*cosine+up.z*sine};
	PEVector u={-right.x*sine+up.x*cosine,-right.y*sine+up.y*cosine,-right.z*sine+up.z*cosine};
	flags(node); glBegin(GL_TRIANGLES);
	static const int corners[]={0,1,2,0,2,3};
	for (int i=0;i<6;i++)
	{
		int corner=corners[i]; float x=(corner==1 || corner==2) ? 1 : 0,y=corner>=2 ? 1 : 0;
		float dx=(x-node->pivotX)*node->width*node->scale,dy=(node->pivotY-y)*node->height*node->scale;
		glTexCoord2f(node->u+x*node->uvWidth,node->v+y*node->uvHeight);
		glVertex3f(node->x+r.x*dx+u.x*dy,node->y+r.y*dx+u.y*dy,node->z+r.z*dx+u.z*dy);
	}
	glEnd();
}

static bool after(const SandboxPresentationNode* previous,const SandboxPresentationNode* next,int view)
{
	if ((previous->type==3)!=(next->type==3)) return next->type==3;
	if (previous->layer!=next->layer) return previous->layer>next->layer;
	if (previous->type!=3 || next->type!=3) return false;
	PEVector camera=gSandboxViews[view].camera;
	float ax=previous->x-camera.x,ay=previous->y-camera.y,az=previous->z-camera.z;
	float bx=next->x-camera.x,by=next->y-camera.y,bz=next->z-camera.z;
	return ax*ax+ay*ay+az*az<bx*bx+by*by+bz*bz;
}

void Sandbox_RenderPresentation(int view,int width,int height)
{
	for (int i=0;i<SANDBOX_IMAGES;i++) if (textures[i] && (!gSandboxImages[i].material.rgba || versions[i]!=gSandboxImages[i].generation))
	{ glDeleteTextures(1,&textures[i]); textures[i]=0; versions[i]=0; }
	if (!gSandboxPresentation.count || view<0 || view>=SANDBOX_VIEWS || width<1 || height<1) return;
	GLboolean lighting=glIsEnabled(GL_LIGHTING),cull=glIsEnabled(GL_CULL_FACE),fog=glIsEnabled(GL_FOG);
	GLboolean depth=glIsEnabled(GL_DEPTH_TEST),blend=glIsEnabled(GL_BLEND),textured=glIsEnabled(GL_TEXTURE_2D),write;
	GLint source,destination,bound;
	glGetBooleanv(GL_DEPTH_WRITEMASK,&write); glGetIntegerv(GL_BLEND_SRC_RGB,&source); glGetIntegerv(GL_BLEND_DST_RGB,&destination);
	glGetIntegerv(GL_TEXTURE_BINDING_2D,&bound);
	int order[SANDBOX_PRESENTATION_NODES],count=0;
	for (int i=0;i<gSandboxPresentation.count;i++)
	{
		const SandboxPresentationNode* node=&gSandboxPresentation.nodes[i];
		if (node->view && node->view!=view+1) continue;
		int at=count++;
		while (at>0 && after(&gSandboxPresentation.nodes[order[at-1]],node,view)) { order[at]=order[at-1]; at--; }
		order[at]=i;
	}
	glDisable(GL_LIGHTING); glDisable(GL_CULL_FACE); glDisable(GL_FOG);
	for (int i=0;i<count;i++) if (gSandboxPresentation.nodes[order[i]].type==3) billboard(&gSandboxPresentation.nodes[order[i]],view);
	glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity();
	glOrtho(0,width,height,0,-10000000,10000000);
	glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
	float sx=width/gSandboxPresentation.referenceWidth,sy=height/gSandboxPresentation.referenceHeight;
	if (!gSandboxPresentation.stretch)
	{
		float scale=fminf(sx,sy);
		glTranslatef((width-gSandboxPresentation.referenceWidth*scale)*.5f,(height-gSandboxPresentation.referenceHeight*scale)*.5f,0); sx=sy=scale;
	}
	glScalef(sx,sy,1);
	for (int i=0;i<count;i++) if (gSandboxPresentation.nodes[order[i]].type!=3) screen(&gSandboxPresentation.nodes[order[i]]);
	glPopMatrix(); glMatrixMode(GL_PROJECTION); glPopMatrix(); glMatrixMode(GL_MODELVIEW);
	glDepthMask(write); enable(GL_DEPTH_TEST,depth); enable(GL_BLEND,blend); enable(GL_TEXTURE_2D,textured);
	glBlendFunc((GLenum)source,(GLenum)destination); glBindTexture(GL_TEXTURE_2D,(GLuint)bound);
	enable(GL_LIGHTING,lighting); enable(GL_CULL_FACE,cull); enable(GL_FOG,fog);
}
