#pragma once
#include <stdbool.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
bool Sandbox_SaveCheckpoint(const char* key,const char* text,size_t length,char* error,size_t capacity);
bool Sandbox_LoadCheckpoint(const char* key,char** text,size_t* length,char* error,size_t capacity);
#ifdef __cplusplus
}
#endif
