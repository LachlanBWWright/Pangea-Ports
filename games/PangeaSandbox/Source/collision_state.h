#pragma once
#include "sandbox.h"
enum { SANDBOX_CONTACT_EVENTS=1024, SANDBOX_COLLISION_CATEGORIES=18 };
typedef struct { PangeaScriptObjectHandle a,b; PEVector normal; int phase; bool sensor; } SandboxContact;
typedef struct { char names[16][48]; } SandboxCollisionLayers;
#ifdef __cplusplus
extern "C" {
#endif
const PangeaScriptCollisionCategory* Sandbox_CollisionCategories(void);
int Sandbox_CollisionCategoryCount(void);
bool Sandbox_CollisionLayer(const char* name,unsigned* mask);
bool Sandbox_DefineCollisionLayer(const char* name,unsigned bit);
const char* Sandbox_CollisionMask(unsigned mask);
void Sandbox_CollisionReset(void);
void Sandbox_ContactsReset(void);
void Sandbox_CollisionCapture(SandboxCollisionLayers* output);
bool Sandbox_CollisionValidate(const SandboxCollisionLayers* layers);
bool Sandbox_CollisionRestore(const SandboxCollisionLayers* layers);
void Sandbox_ContactBegin(void);
void Sandbox_ContactRecord(PangeaScriptObjectHandle a,PangeaScriptObjectHandle b,PEVector normal,bool sensor);
void Sandbox_ContactEnd(void);
int Sandbox_Contacts(SandboxContact* output,int capacity,unsigned* dropped);
void Sandbox_AddCollisionModule(struct lua_State* lua);
#ifdef __cplusplus
}
#endif
