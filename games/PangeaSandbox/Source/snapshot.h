#pragma once
#include "sandbox.h"

enum { SANDBOX_SNAPSHOT_BYTES=1024*1024 };
#ifdef __cplusplus
extern "C" {
#endif
bool Sandbox_CaptureSnapshot(const char* controller,char** output,char* error,size_t capacity);
bool Sandbox_RestoreSnapshot(const char* source,size_t length,char** controller,PangeaScriptObjectHandle* handles,int* count,char* error,size_t capacity);
void Sandbox_AddSnapshotModule(struct lua_State* lua);
#ifdef __cplusplus
}
#endif
