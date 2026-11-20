#pragma once
#include "pangea_engine.h"
#define SANDBOX_VIEWS 4
struct lua_State;
typedef struct {
 PEVector camera,target,up;
 float fov,nearClip,farClip,orthoHeight;
 float x,y,width,height;
 bool orthographic,enabled;
} SandboxView;
typedef struct {
 PEColor clear,ambient,diffuse,fog;
 PEVector light;
 float fogStart,fogEnd;
 bool lighting,fogEnabled;
} SandboxEnvironment;
#ifdef __cplusplus
extern "C" {
#endif
extern SandboxView gSandboxViews[SANDBOX_VIEWS];
extern SandboxEnvironment gSandboxEnvironment;
void Sandbox_CamerasReset(void);
bool Sandbox_ViewValid(const SandboxView* view);
bool Sandbox_EnvironmentValid(const SandboxEnvironment* environment);
bool Sandbox_CameraBasis(const SandboxView* view,PEVector* right,PEVector* up,PEVector* forward);
bool Sandbox_CameraProject(const SandboxView* view,float aspect,PEVector point,PEVector* screen);
bool Sandbox_CameraRay(const SandboxView* view,float aspect,float x,float y,PEVector* origin,PEVector* direction);
bool Sandbox_CameraSphereVisible(const SandboxView* view,float aspect,PEVector center,float radius);
void Sandbox_AddCameraModule(struct lua_State* lua);
#ifdef __cplusplus
}
#endif
