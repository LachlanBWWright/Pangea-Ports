#include "Pomme.h"
#include "PommeFiles.h"
#include "../../extern/Pomme/src/QD3D/3DMFInternal.h"
#include <vector>

static uint32_t ReadWord(const std::vector<unsigned char>& bytes, size_t offset)
{
	return uint32_t(bytes[offset]) << 24 | uint32_t(bytes[offset + 1]) << 16
		| uint32_t(bytes[offset + 2]) << 8 | bytes[offset + 3];
}

static bool CheckChunks(const std::vector<unsigned char>& bytes, size_t start, size_t end, unsigned depth)
{
	if (depth > 64) return false;
	unsigned groups = 0;
	while (start < end)
	{
		if (end - start < 8) return false;
		uint32_t kind = ReadWord(bytes, start);
		size_t length = ReadWord(bytes, start + 4);
		start += 8;
		if (length > end - start) return false;
		if (kind == 'bgng' && ++groups + depth > 64) return false;
		if (kind == 'endg' && groups > 0) groups--;
		if (kind == 'cntr' && !CheckChunks(bytes, start, start + length, depth + groups + 1)) return false;
		start += length;
	}
	return true;
}

static bool CheckEnvelope(std::istream& input)
{
	// The legacy parser can loop without advancing when a container is truncated.
	input.seekg(0, std::ios::end);
	auto length = input.tellg();
	if (length < 24 || length > 64 * 1024 * 1024) return false;
	input.seekg(0);
	std::vector<unsigned char> bytes(static_cast<size_t>(length));
	input.read(reinterpret_cast<char*>(bytes.data()), length);
	input.seekg(0);
	return input.good() && CheckChunks(bytes, 24, bytes.size(), 0);
}

extern "C" TQ3MetaFile* NanosaurScript_Read3DMF(const FSSpec* spec)
{
	short refNum;
	if (FSpOpenDF(spec, fsRdPerm, &refNum) != noErr)
		return nullptr;
	TQ3MetaFile* model = __Q3Alloc<TQ3MetaFile>(1, '3DMF');
	try
	{
		auto& input = Pomme::Files::GetStream(refNum);
		if (!CheckEnvelope(input))
		{
			FSClose(refNum);
			Q3MetaFile_Dispose(model);
			return nullptr;
		}
		Q3MetaFileParser(input, *model).Parse3DMF();
	}
	catch (...)
	{
		FSClose(refNum);
		Q3MetaFile_Dispose(model);
		return nullptr;
	}
	FSClose(refNum);
	return model;
}
