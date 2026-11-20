#include "query_shapes.h"
#include "mesh_collision.h"
#include <math.h>

typedef struct { double x,y,z; } V;
typedef struct { V a,b; double radius,time; V delta; unsigned visits; bool exhausted; PangeaScriptCollisionHit hit; PangeaScriptObjectHandle object; } Query;
static V add(V a,V b) { return (V){a.x+b.x,a.y+b.y,a.z+b.z}; }
static V sub(V a,V b) { return (V){a.x-b.x,a.y-b.y,a.z-b.z}; }
static V mul(V a,double s) { return (V){a.x*s,a.y*s,a.z*s}; }
static double dot(V a,V b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
static V cross(V a,V b) { return (V){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
static double clamp(double x) { return fmin(1,fmax(0,x)); }
static V vector(PangeaScriptVector3 p) { return (V){p.x,p.y,p.z}; }
static PangeaScriptVector3 script(V p) { return (PangeaScriptVector3){p.x,p.y,p.z}; }
static bool finite_vector(PangeaScriptVector3 p) { return isfinite(p.x)&&isfinite(p.y)&&isfinite(p.z); }
static V closest_edge(V p,V a,V b)
{
 V d=sub(b,a); double length=dot(d,d);
 return length<1e-30?a:add(a,mul(d,clamp(dot(sub(p,a),d)/length)));
}

static V closest_triangle(V p,V a,V b,V c)
{
 V ab=sub(b,a),ac=sub(c,a),ap=sub(p,a); double d1=dot(ab,ap),d2=dot(ac,ap);
 V normal=cross(ab,ac);
 if(dot(normal,normal)<1e-30)
 {
  V first=closest_edge(p,a,b),second=closest_edge(p,b,c),third=closest_edge(p,c,a);
  if(dot(sub(p,second),sub(p,second))<dot(sub(p,first),sub(p,first))) first=second;
  return dot(sub(p,third),sub(p,third))<dot(sub(p,first),sub(p,first))?third:first;
 }
 if(d1<=0&&d2<=0) return a;
 V bp=sub(p,b); double d3=dot(ab,bp),d4=dot(ac,bp);
 if(d3>=0&&d4<=d3) return b;
 double vc=d1*d4-d3*d2;
 if(vc<=0&&d1>=0&&d3<=0) return add(a,mul(ab,d1/(d1-d3)));
 V cp=sub(p,c); double d5=dot(ab,cp),d6=dot(ac,cp);
 if(d6>=0&&d5<=d6) return c;
 double vb=d5*d2-d1*d6;
 if(vb<=0&&d2>=0&&d6<=0) return add(a,mul(ac,d2/(d2-d6)));
 double va=d3*d6-d5*d4;
 if(va<=0&&(d4-d3)>=0&&(d5-d6)>=0) return add(b,mul(sub(c,b),(d4-d3)/((d4-d3)+(d5-d6))));
 double denominator=va+vb+vc;
 if(fabs(denominator)<1e-30) return a;
 return add(a,add(mul(ab,vb/denominator),mul(ac,vc/denominator)));
}

static double pair_distance(V p,V q,V* outP,V* outQ)
{
 *outP=p; *outQ=q; V d=sub(p,q); return dot(d,d);
}

static double segment_distance(V p,V q,V a,V b,V* outP,V* outQ)
{
 V d=sub(q,p),e=sub(b,a),r=sub(p,a); double aa=dot(d,d),ee=dot(e,e),s=0,t=0;
 if(aa<1e-30&&ee<1e-30) return pair_distance(p,a,outP,outQ);
 if(aa<1e-30) t=clamp(dot(e,r)/ee);
 else if(ee<1e-30) s=clamp(-dot(d,r)/aa);
 else
 {
  double de=dot(d,e),dr=dot(d,r),er=dot(e,r),den=aa*ee-de*de;
  if(den>1e-30) s=clamp((de*er-dr*ee)/den);
  t=(de*s+er)/ee;
  if(t<0) { t=0; s=clamp(-dr/aa); }
  else if(t>1) { t=1; s=clamp((de-dr)/aa); }
 }
 return pair_distance(add(p,mul(d,s)),add(a,mul(e,t)),outP,outQ);
}

static double triangle_distance(V p,V q,const PangeaScriptTriangle* triangle,V* outP,V* outQ)
{
 V a=vector(triangle->vertices[0]),b=vector(triangle->vertices[1]),c=vector(triangle->vertices[2]);
 V n=cross(sub(b,a),sub(c,a)),direction=sub(q,p); double denominator=dot(n,direction);
 if(fabs(denominator)>1e-30)
 {
  double t=dot(n,sub(a,p))/denominator;
  if(t>=0&&t<=1)
  {
   V point=add(p,mul(direction,t)),nearest=closest_triangle(point,a,b,c);
   if(dot(sub(point,nearest),sub(point,nearest))<1e-20) return pair_distance(point,point,outP,outQ);
  }
 }
 double best=pair_distance(p,closest_triangle(p,a,b,c),outP,outQ); V x,y;
 double value=pair_distance(q,closest_triangle(q,a,b,c),&x,&y);
 if(value<best) { best=value; *outP=x; *outQ=y; }
 V vertices[]={a,b,c};
 for(int i=0;i<3;i++)
 {
  value=segment_distance(p,q,vertices[i],vertices[(i+1)%3],&x,&y);
  if(value<best) { best=value; *outP=x; *outQ=y; }
 }
 return best;
}

static double distance_at(const Query* query,const PangeaScriptTriangle* triangle,double time,V* p,V* q)
{
 V shift=mul(query->delta,time);
 return triangle_distance(add(query->a,shift),add(query->b,shift),triangle,p,q);
}

static bool visit(const PangeaScriptTriangle* triangle,void* context)
{
 Query* query=context;
 if(++query->visits>32768) { query->exhausted=true; return false; }
 double end=query->hit.surface?query->time:1,lo=0,hi=end; V p,q;
 double threshold=query->radius*query->radius*(1+1e-10)+1e-24;
 double initial=distance_at(query,triangle,0,&p,&q),time=0;
 if(initial>threshold)
 {
  if(dot(query->delta,query->delta)<1e-30) return true;
  // Distance between translated convex sets is convex; find its minimum before the first contact.
  for(int i=0;i<60;i++)
  {
   double left=(2*lo+hi)/3,right=(lo+2*hi)/3; V unusedP,unusedQ;
   if(distance_at(query,triangle,left,&unusedP,&unusedQ)<distance_at(query,triangle,right,&unusedP,&unusedQ)) hi=right;
   else lo=left;
  }
  double minimum=(lo+hi)/2;
  double minimumDistance=distance_at(query,triangle,minimum,&p,&q);
  double endpointDistance=distance_at(query,triangle,end,&p,&q);
  if(endpointDistance<minimumDistance) { minimum=end; minimumDistance=endpointDistance; }
  if(minimumDistance>threshold)
  {
   // An unresolved subpixel interval must not silently miss extreme-speed contacts.
   double uncertainty=sqrt(dot(query->delta,query->delta))*(hi-lo)/2;
   if(sqrt(minimumDistance)-uncertainty<=query->radius) { query->exhausted=true; return false; }
   return true;
  }
  lo=0; hi=minimum;
  for(int i=0;i<48;i++) { double mid=(lo+hi)/2; if(distance_at(query,triangle,mid,&p,&q)<=threshold) hi=mid; else lo=mid; }
  time=hi; distance_at(query,triangle,time,&p,&q);
 }
 if(query->hit.surface&&query->time<=time) return true;
 V normal=sub(p,q); double length=sqrt(dot(normal,normal));
 if(length<1e-12)
 {
  normal=cross(sub(vector(triangle->vertices[1]),vector(triangle->vertices[0])),sub(vector(triangle->vertices[2]),vector(triangle->vertices[0])));
  length=sqrt(dot(normal,normal)); if(dot(normal,query->delta)>0) normal=mul(normal,-1);
 }
 normal=length>1e-12?mul(normal,1/length):(V){0,1,0};
 query->hit=(PangeaScriptCollisionHit){triangle->surface,query->object,time,script(q),script(normal)};
 query->time=time;
 return true;
}

static bool inside(V p,const PangeaScriptBounds* box)
{
 return p.x>=box->min.x&&p.x<=box->max.x&&p.y>=box->min.y&&p.y<=box->max.y&&p.z>=box->min.z&&p.z<=box->max.z;
}

static void box_triangles(Query* query,const PangeaScriptBounds* box)
{
 if(inside(query->a,box)||inside(query->b,box))
 {
  V p=inside(query->a,box)?query->a:query->b;
  double distances[]={p.x-box->min.x,box->max.x-p.x,p.y-box->min.y,box->max.y-p.y,p.z-box->min.z,box->max.z-p.z};
  V normals[]={{-1,0,0},{1,0,0},{0,-1,0},{0,1,0},{0,0,-1},{0,0,1}};
  int face=0; for(int i=1;i<6;i++) if(distances[i]<distances[face]) face=i;
  query->hit=(PangeaScriptCollisionHit){PANGEA_SCRIPT_SURFACE_OBJECT,query->object,0,script(add(p,mul(normals[face],distances[face]))),script(normals[face])}; query->time=0; return;
 }
 PangeaScriptVector3 corners[8];
 for(int i=0;i<8;i++) corners[i]=(PangeaScriptVector3){i&1?box->max.x:box->min.x,i&2?box->max.y:box->min.y,i&4?box->max.z:box->min.z};
 const int faces[12][3]={{0,1,3},{0,3,2},{4,6,7},{4,7,5},{0,4,5},{0,5,1},{2,3,7},{2,7,6},{0,2,6},{0,6,4},{1,5,7},{1,7,3}};
 for(int i=0;i<12&&!query->exhausted;i++)
 {
  PangeaScriptTriangle triangle={.surface=PANGEA_SCRIPT_SURFACE_OBJECT};
  for(int j=0;j<3;j++) triangle.vertices[j]=corners[faces[i][j]];
  visit(&triangle,query);
 }
}

PangeaScriptStatus Sandbox_QueryCapsule(PangeaScriptVector3 a,PangeaScriptVector3 b,float radius,
 PangeaScriptVector3 delta,unsigned mask,PangeaScriptObjectHandle ignore,PangeaScriptCollisionHit* hit)
{
 if(!hit||!finite_vector(a)||!finite_vector(b)||!finite_vector(delta)||!isfinite(radius)||radius<=0||mask>65535) return PANGEA_SCRIPT_BAD_ARGUMENT;
 *hit=(PangeaScriptCollisionHit){0}; Query query={.a=vector(a),.b=vector(b),.radius=radius,.delta=vector(delta)};
 PangeaScriptBounds broad;
 broad.min=(PangeaScriptVector3){fminf(a.x,b.x)+fminf(0,delta.x)-radius,fminf(a.y,b.y)+fminf(0,delta.y)-radius,fminf(a.z,b.z)+fminf(0,delta.z)-radius};
 broad.max=(PangeaScriptVector3){fmaxf(a.x,b.x)+fmaxf(0,delta.x)+radius,fmaxf(a.y,b.y)+fmaxf(0,delta.y)+radius,fmaxf(a.z,b.z)+fmaxf(0,delta.z)+radius};
 if(!finite_vector(broad.min)||!finite_vector(broad.max)) return PANGEA_SCRIPT_BAD_ARGUMENT;
 if(mask&1) Sandbox_Geometry(&broad,PANGEA_SCRIPT_SURFACE_TERRAIN,visit,&query);
 PangeaScriptObjectHandle actors[SANDBOX_ACTORS]; int count=0;
 Sandbox_Overlap(&broad,mask,actors,SANDBOX_ACTORS,&count);
 for(int i=0;i<count&&!query.exhausted;i++)
 {
  if(actors[i].id==ignore.id&&actors[i].generation==ignore.generation) continue;
  query.object=actors[i];
  if(Sandbox_UsesMeshGeometry(actors[i]))
  {
   PangeaScriptStatus status=Sandbox_MeshTriangles(actors[i],&broad,visit,&query);
   if(status!=PANGEA_SCRIPT_OK) return status;
  }
  else { PangeaScriptBounds box; if(PangeaScript_GetObjectBounds(actors[i],&box)) box_triangles(&query,&box); }
 }
 if(query.exhausted) return PANGEA_SCRIPT_BUDGET_EXCEEDED;
 *hit=query.hit; return PANGEA_SCRIPT_OK;
}
