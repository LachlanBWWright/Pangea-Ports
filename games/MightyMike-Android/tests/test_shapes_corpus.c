#include "../src/Drivers/Shape.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static uint8_t* corpus;
static size_t corpusSize;

Handle LoadRawFile(const char* path)
{
	(void)path;
	Handle handle = NewHandle(corpusSize);
	assert(handle);
	memcpy(*handle, corpus, corpusSize);
	return handle;
}

void DoAssert(const char* message, const char* file, int line)
{
	fprintf(stderr, "%s:%d: %s\n", file, line, message);
	abort();
}

static void Retry(const uint8_t* valid, size_t size)
{
	corpus = (uint8_t*)valid;
	corpusSize = size;
	LoadShapeTable("corpus", 0);
	assert(gShapeTableHandle[0] && gSHAPE_HEADER_Ptrs[0][0]);
	const FrameHeader* frame = GetFrameHeader(0, 0, 0, NULL, NULL);
	assert(frame->width > 0 && frame->height > 0);
	ZapShapeTable(0);
	assert(!gShapeTableHandle[0] && !gSHAPE_HEADER_Ptrs[0][0]);
}

static void NestedOffsets(const uint8_t* valid, size_t size)
{
	corpus = (uint8_t*)valid;
	corpusSize = size;
	Handle decoded = LoadShapeFile("valid");
	assert(decoded);
	size_t length = GetHandleSize(decoded);
	uint8_t* packed = calloc(length + 8, 1);
	assert(packed);
	for (int i = 0; i < 4; i++) packed[i] = (uint32_t)length >> (24 - i * 8);
	packed[7] = 2;
	const uint8_t* raw = (uint8_t*)*decoded;
	size_t list = ReadShapeTableI32(raw + 4);
	size_t shape = ReadShapeTableI32(raw + list + 2);
	size_t frames = shape + ReadShapeTableI32(raw + shape + 2);
	size_t animations = shape + ReadShapeTableI32(raw + shape + 6);
	size_t frame = shape + ReadShapeTableI32(raw + frames + 2);
	size_t fields[] = {0, 4, list + 2, shape + 2, shape + 6, frames + 2,
		animations + 2, frame + 8, frame + 12};
	for (unsigned i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
	{
		memcpy(packed + 8, raw, length);
		memset(packed + 8 + fields[i], 127, 4);
		corpus = packed;
		corpusSize = length + 8;
		LoadShapeTable("invalid nested offset", 0);
		assert(!gShapeTableHandle[0]);
		Retry(valid, size);
	}
	DisposeHandle(decoded);
	free(packed);
}

int main(int argc, char** argv)
{
	assert(argc >= 2);
	FILE* file = fopen(argv[1], "rb");
	assert(file && !fseek(file, 0, SEEK_END));
	size_t size = ftell(file);
	rewind(file);
	uint8_t* valid = malloc(size);
	uint8_t* damaged = malloc(size);
	assert(valid && damaged && fread(valid, 1, size, file) == size);
	fclose(file);
	Retry(valid, size);
	NestedOffsets(valid, size);
	for (unsigned field = 0; field < 8; field++)
	{
		memcpy(damaged, valid, size);
		damaged[field] = 255;
		corpus = damaged;
		corpusSize = size;
		LoadShapeTable("invalid packed header", 0);
		assert(!gShapeTableHandle[0]);
		Retry(valid, size);
	}
	unsigned iterations = argc > 2 ? strtoul(argv[2], NULL, 10) : 512;
	uint32_t random = 0x50414e47;
	for (unsigned i = 0; i < iterations; i++)
	{
		memcpy(damaged, valid, size);
		random = random * 1664525 + 1013904223;
		corpus = damaged;
		corpusSize = i < 64 ? i : random % size;
		LoadShapeTable("truncated", 0);
		assert(!gShapeTableHandle[0]);
		Retry(valid, size);
		corpus = damaged;
		corpusSize = size;
		for (unsigned j = 0; j < 4; j++)
		{
			random = random * 1664525 + 1013904223;
			damaged[random % size] ^= (uint8_t)(random >> 24);
		}
		LoadShapeTable("mutated", 0);
		ZapShapeTable(0);
		Retry(valid, size);
	}
	free(valid);
	free(damaged);
	printf("Shapes corpus: 8 bad headers, 9 nested offsets, %u truncations, %u mutations, %u valid retries\n", iterations, iterations, iterations * 2 + 18);
	return 0;
}
