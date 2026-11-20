#include "snapshot_extensions.h"
#include "pangea_animation.h"
#include <cmath>
#include <map>
#include <cstring>
#include <algorithm>
#include <cfloat>

static SnapshotJSON color(PEColor c) { return {c.r,c.g,c.b,c.a}; }
static bool decodeColor(const SnapshotJSON& v,PEColor* c)
{
 if (!v.is_array() || v.size()!=4) return false;
 float* channels[]={&c->r,&c->g,&c->b,&c->a};
 for (int i=0;i<4;i++) if (!Sandbox_SnapshotNumber(v[i],channels[i]) || *channels[i]<0 || *channels[i]>1) return false;
 return true;
}
static bool vector(const SnapshotJSON& v,const char* key,PEVector* out)
{ auto i=v.find(key); return i!=v.end() && Sandbox_DecodeVector(*i,out); }
static bool number(const SnapshotJSON& v,const char* key,float* out)
{
 auto i=v.find(key); if (i==v.end() || !i->is_number()) return false;
 double n=i->get<double>(); if (!std::isfinite(n) || std::abs(n)>1000000000) return false;
 *out=static_cast<float>(n); return true;
}
static bool boolean(const SnapshotJSON& v,const char* key,bool* out)
{ auto i=v.find(key); if (i==v.end() || !i->is_boolean()) return false; *out=i->get<bool>(); return true; }

SnapshotJSON Sandbox_EncodeExtensions()
{
 SnapshotJSON views=SnapshotJSON::array(),transforms=SnapshotJSON::array();
 for (const auto& v:gSandboxViews) views.push_back({{"camera",Sandbox_EncodeVector(v.camera)},{"target",Sandbox_EncodeVector(v.target)},
  {"up",Sandbox_EncodeVector(v.up)},{"fov",v.fov},{"near",v.nearClip},{"far",v.farClip},{"orthoHeight",v.orthoHeight},
  {"x",v.x},{"y",v.y},{"width",v.width},{"height",v.height},{"orthographic",v.orthographic},{"enabled",v.enabled}});
 for (const auto& actor:gWorld.actors)
 {
  if (!actor.active || !PangeaScript_ObjectExists(actor.handle)) continue;
  SandboxTransformState s={}; if (!Sandbox_CaptureTransform(&actor,&s)) return nullptr;
  SnapshotJSON matrix=SnapshotJSON::array(); for (float n:s.matrix) matrix.push_back(n);
  transforms.push_back({{"attached",s.attached},{"worldOverride",s.worldOverride},{"joint",s.joint},
   {"parent",s.parent.id},{"parentGeneration",s.parent.generation},{"position",Sandbox_EncodeVector(s.position)},
   {"rotation",Sandbox_EncodeVector(s.rotation)},{"scale",Sandbox_EncodeVector(s.scale)},{"matrix",matrix}});
 }
 const auto& e=gSandboxEnvironment;
 SandboxCollisionLayers layers; Sandbox_CollisionCapture(&layers);
 SnapshotJSON names=SnapshotJSON::array(); for (const auto& name:layers.names) names.push_back(name);
 return {{"version",1},{"views",views},{"transforms",transforms},{"layers",names},{"environment",{{"clear",color(e.clear)},
  {"ambient",color(e.ambient)},{"diffuse",color(e.diffuse)},{"fog",color(e.fog)},{"light",Sandbox_EncodeVector(e.light)},
  {"fogStart",e.fogStart},{"fogEnd",e.fogEnd},{"lighting",e.lighting},{"fogEnabled",e.fogEnabled}}}};
}

static bool decodeView(const SnapshotJSON& v,SandboxView* s)
{
 return v.is_object() && vector(v,"camera",&s->camera) && vector(v,"target",&s->target) && vector(v,"up",&s->up) &&
  number(v,"fov",&s->fov) && number(v,"near",&s->nearClip) && number(v,"far",&s->farClip) && number(v,"orthoHeight",&s->orthoHeight) &&
  number(v,"x",&s->x) && number(v,"y",&s->y) && number(v,"width",&s->width) && number(v,"height",&s->height) &&
  boolean(v,"orthographic",&s->orthographic) && boolean(v,"enabled",&s->enabled) && Sandbox_ViewValid(s);
}
static bool decodeEnvironment(const SnapshotJSON& v,SandboxEnvironment* e)
{
 if (!v.is_object()) return false;
 const char* names[]={"clear","ambient","diffuse","fog"}; PEColor* fields[]={&e->clear,&e->ambient,&e->diffuse,&e->fog};
 for (int i=0;i<4;i++) { auto c=v.find(names[i]); if (c==v.end() || !decodeColor(*c,fields[i])) return false; }
 return vector(v,"light",&e->light) && number(v,"fogStart",&e->fogStart) && number(v,"fogEnd",&e->fogEnd) &&
  boolean(v,"lighting",&e->lighting) && boolean(v,"fogEnabled",&e->fogEnabled) && Sandbox_EnvironmentValid(e);
}
static bool decodeTransform(const SnapshotJSON& v,SandboxTransformState* s)
{
 if (!v.is_object() || !boolean(v,"attached",&s->attached) || !boolean(v,"worldOverride",&s->worldOverride) ||
  !vector(v,"position",&s->position) || !vector(v,"rotation",&s->rotation) || !vector(v,"scale",&s->scale)) return false;
 for (float n:{s->scale.x,s->scale.y,s->scale.z}) if (std::abs(n)<.000001f) return false;
 auto joint=v.find("joint"),parent=v.find("parent"),generation=v.find("parentGeneration"),matrix=v.find("matrix");
 if (joint==v.end() || !joint->is_number_integer() || parent==v.end() || !parent->is_number_integer() ||
  generation==v.end() || !generation->is_number_integer() || matrix==v.end() || !matrix->is_array() || matrix->size()!=16) return false;
 int64_t j=joint->get<int64_t>(),p=parent->get<int64_t>(),g=generation->get<int64_t>();
 if (j< -1 || j>=PE_ANIMATION_BONES || p<0 || p>SANDBOX_ACTORS || g<0 || g>UINT32_MAX || (s->attached && (!p || !g))) return false;
 s->joint=static_cast<int>(j); s->parent={static_cast<int>(p),static_cast<uint32_t>(g)};
 for (int i=0;i<16;i++)
 {
  if (!(*matrix)[i].is_number()) return false;
  double n=(*matrix)[i].get<double>(); if (!std::isfinite(n) || std::abs(n)>FLT_MAX) return false;
  s->matrix[i]=static_cast<float>(n);
 }
 return s->matrix[3]==0 && s->matrix[7]==0 && s->matrix[11]==0 && s->matrix[15]==1;
}
bool Sandbox_DecodeExtensions(const SnapshotJSON& root,const SnapshotJSON& actors,SandboxSnapshotExtensions* out)
{
 auto found=root.find("extensions"); if (found==root.end()) return true;
 const auto& v=*found;
 if (!v.is_object() || v.size()!=5 || !v.contains("version") || v["version"]!=1 || !v.contains("views") ||
  !v["views"].is_array() || v["views"].size()!=SANDBOX_VIEWS || !v.contains("environment") ||
  !decodeEnvironment(v["environment"],&out->environment) || !v.contains("transforms") || !v["transforms"].is_array() ||
  v["transforms"].size()!=actors.size()) return false;
 if (!v.contains("layers") || !v["layers"].is_array() || v["layers"].size()!=16) return false;
 for (int i=0;i<16;i++)
 {
  const auto& name=v["layers"][i]; if (!name.is_string()) return false;
  const auto& text=name.get_ref<const std::string&>();
  if (text.empty() || text.size()>=48 || text.find('\0')!=std::string::npos) return false;
  memcpy(out->layers.names[i],text.c_str(),text.size()+1);
 }
 if (!Sandbox_CollisionValidate(&out->layers)) return false;
 for (int i=0;i<SANDBOX_VIEWS;i++) if (!decodeView(v["views"][i],&out->views[i])) return false;
 std::map<std::pair<int,uint32_t>,int> ids;
 for (size_t i=0;i<actors.size();i++) ids[{actors[i]["previous"]["id"].get<int>(),actors[i]["previous"]["generation"].get<uint32_t>()}]=static_cast<int>(i);
 for (const auto& t:v["transforms"])
 {
  SandboxTransformState state={}; if (!decodeTransform(t,&state)) return false;
  int parent=-1;
  if (state.attached) { auto i=ids.find({state.parent.id,state.parent.generation}); if (i==ids.end()) return false; parent=i->second; }
  out->parents.push_back(parent); out->transforms.push_back(state);
 }
 for (size_t i=0;i<out->parents.size();i++)
 {
  int cursor=static_cast<int>(i);
  for (size_t depth=0;cursor>=0;depth++) { if (depth>=out->parents.size()) return false; cursor=out->parents[cursor]; }
 }
 out->present=true; return true;
}
bool Sandbox_PublishExtensions(const SandboxSnapshotExtensions& s,const PangeaScriptObjectHandle* handles)
{
 if (!s.present) return true;
 bool done[SANDBOX_ACTORS]={};
 for (size_t pass=0;pass<s.transforms.size();pass++)
 {
  for (size_t i=0;i<s.transforms.size();i++)
  {
   if (done[i] || (s.parents[i]>=0 && !done[s.parents[i]])) continue;
   auto state=s.transforms[i]; if (state.attached) state.parent=handles[s.parents[i]];
   if (!Sandbox_RestoreTransform(Sandbox_Actor(handles[i]),&state)) return false;
   done[i]=true;
  }
 }
 for (int i=0;i<SANDBOX_VIEWS;i++) gSandboxViews[i]=s.views[i];
 gSandboxEnvironment=s.environment;
 if (!Sandbox_CollisionRestore(&s.layers)) return false;
 gWorld.camera=s.views[0].camera; gWorld.target=s.views[0].target; gWorld.fov=s.views[0].fov;
 return true;
}

static std::array<float,16> compose(PEVector p,PEVector r,PEVector s)
{
 float cx=cosf(r.x),sx=sinf(r.x),cy=cosf(r.y),sy=sinf(r.y),cz=cosf(r.z),sz=sinf(r.z);
 return {cy*cz*s.x,cy*sz*s.x,-sy*s.x,0,(sx*sy*cz-cx*sz)*s.y,(sx*sy*sz+cx*cz)*s.y,sx*cy*s.y,0,
  (cx*sy*cz+sx*sz)*s.z,(cx*sy*sz-sx*cz)*s.z,cx*cy*s.z,0,p.x,p.y,p.z,1};
}
static std::array<float,16> multiply(const std::array<float,16>& a,const std::array<float,16>& b)
{
 std::array<float,16> result={};
 for (int c=0;c<4;c++) for (int r=0;r<4;r++) for (int k=0;k<4;k++) result[c*4+r]+=a[k*4+r]*b[c*4+k];
 return result;
}
bool Sandbox_ValidateSnapshotTransforms(const SandboxSnapshotExtensions& s,const std::vector<SandboxActor>& actors,
 const std::vector<std::array<float,16>>& joints)
{
 std::vector<std::array<float,16>> matrices(s.transforms.size()); std::vector<bool> done(s.transforms.size(),false);
 for (size_t pass=0;pass<s.transforms.size();pass++) for (size_t i=0;i<s.transforms.size();i++)
 {
  if (done[i] || (s.parents[i]>=0 && !done[s.parents[i]])) continue;
  const auto& t=s.transforms[i];
  if (t.attached)
  {
   auto parent=matrices[s.parents[i]]; if (t.joint>=0) parent=multiply(parent,joints[i]);
   matrices[i]=multiply(parent,compose(t.position,t.rotation,t.scale));
  }
  else if (t.worldOverride) std::copy(t.matrix,t.matrix+16,matrices[i].begin());
  else
  {
   const auto& a=actors[i]; PEVector scale={t.scale.x*a.scale,t.scale.y*a.scale,t.scale.z*a.scale};
   matrices[i]=compose(a.position,a.rotation,scale);
  }
  for (float number:matrices[i]) if (!std::isfinite(number)) return false;
  done[i]=true;
 }
 return true;
}
