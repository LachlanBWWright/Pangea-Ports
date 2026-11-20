#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
	char type[5],name[256];
	int16_t id;
	uint8_t attributes;
	const unsigned char* bytes;
	size_t length;
} PEWorldResource;

typedef struct
{
	unsigned char* storage;
	size_t storageLength;
	PEWorldResource* resources;
	size_t count;
} PEWorldResources;

/* Owns the original fork bytes: unknown resources and reserved fields stay intact. */
bool PEWorldResources_Decode(const unsigned char* bytes,size_t length,PEWorldResources* output,char* error,size_t capacity);
bool PEWorldResources_Load(const char* path,PEWorldResources* output,char* error,size_t capacity);
void PEWorldResources_Dispose(PEWorldResources* world);

#ifdef __cplusplus
}
#endif
