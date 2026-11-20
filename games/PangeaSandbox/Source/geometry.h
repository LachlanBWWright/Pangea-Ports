#pragma once
#include "sandbox.h"
bool Sandbox_ReadMesh(struct lua_State* lua,int table,PEModel* output,char* error,size_t capacity);
bool Sandbox_ReadMaterial(struct lua_State* lua,int table,PEMaterial* material);
void Sandbox_AddGeometryModule(struct lua_State* lua);
void Sandbox_AddTextureDataModule(struct lua_State* lua);
