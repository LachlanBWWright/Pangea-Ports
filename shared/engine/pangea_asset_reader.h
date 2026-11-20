#pragma once
#include "pangea_engine.h"
#include <math.h>
#include <string.h>

typedef struct { const unsigned char* bytes; size_t size,offset; bool valid; } PEReader;
static inline const unsigned char* PERead_Bytes(PEReader* r,size_t size)
{
	if (!r->valid || !r->bytes || r->offset>r->size || size>r->size-r->offset) { r->valid=false; return NULL; }
	const unsigned char* data=r->bytes+r->offset;
	r->offset+=size;
	return data;
}
static inline uint32_t PERead_U32(PEReader* r)
{
	const unsigned char* p=PERead_Bytes(r,4);
	return p ? (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3] : 0;
}
static inline float PERead_Float(PEReader* r)
{
	uint32_t bits=PERead_U32(r);
	float value;
	memcpy(&value,&bits,4);
	if (!isfinite(value)) r->valid=false;
	return value;
}
bool PERead_Texture(PEReader* r,PEModel* model,PEMaterial* material,bool jpeg);
