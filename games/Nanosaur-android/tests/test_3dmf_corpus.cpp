#include "Pomme.h"
#include "PommeFiles.h"
#include "QD3D/QD3D.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

extern "C" TQ3MetaFile* NanosaurScript_Read3DMF(const FSSpec* spec);

int main(int argc, char** argv)
{
	assert(argc == 3);
	Pomme::Files::Init();
	std::ifstream input(argv[1], std::ios::binary);
	std::vector<char> bytes((std::istreambuf_iterator<char>(input)), {});
	assert(bytes.size() > 24);
	std::filesystem::path temporary = argv[2];
	auto load = [&](const std::vector<char>& contents)
	{
		{
			std::ofstream output(temporary, std::ios::binary);
			output.write(contents.data(), contents.size());
		}
		FSSpec spec = Pomme::Files::HostPathToFSSpec(temporary);
		return NanosaurScript_Read3DMF(&spec);
	};
	auto verifyValid = [&]()
	{
		TQ3MetaFile* model = load(bytes);
		assert(model && model->numMeshes > 0 && model->numTopLevelGroups > 0);
		Q3MetaFile_Dispose(model);
	};
	verifyValid();
	for (size_t length = 0; length < 24; length++)
	{
		std::vector<char> truncated(bytes.begin(), bytes.begin() + length);
		TQ3MetaFile* model = load(truncated);
		assert(!model);
		verifyValid();
	}
	for (size_t offset = 0; offset < 16; offset++)
	{
		auto damaged = bytes;
		damaged[offset] ^= 0x7f;
		TQ3MetaFile* model = load(damaged);
		assert(!model);
		verifyValid();
	}
	for (size_t part = 1; part <= 32; part++)
	{
		size_t length = bytes.size() * part / 33;
		std::vector<char> truncated(bytes.begin(), bytes.begin() + length);
		TQ3MetaFile* model = load(truncated);
		if (model) Q3MetaFile_Dispose(model);
		verifyValid();
	}
	bool testedMesh = false;
	for (size_t offset = 24; offset + 60 < bytes.size(); offset++)
	{
		if (bytes[offset] != 't' || bytes[offset + 1] != 'm'
			|| bytes[offset + 2] != 's' || bytes[offset + 3] != 'h') continue;
		auto damaged = bytes;
		for (size_t index = 0; index < 4; index++) damaged[offset + 32 + index] = char(0xff);
		TQ3MetaFile* model = load(damaged);
		assert(!model);
		verifyValid();
		testedMesh = true;
		break;
	}
	assert(testedMesh);
	std::filesystem::remove(temporary);
}
