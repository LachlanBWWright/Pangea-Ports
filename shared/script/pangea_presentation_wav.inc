static const long kScriptWavLimit = 2 * 1024 * 1024;

typedef struct ScriptWavInfo
{
	const unsigned char* samples;
	uint32_t byteCount;
	uint32_t sampleRate;
	uint16_t channels;
	uint16_t frameSize;
} ScriptWavInfo;

static uint32_t ReadWaveLE32(const unsigned char* bytes)
{
	return bytes[0] | (uint32_t)bytes[1]<<8 | (uint32_t)bytes[2]<<16 | (uint32_t)bytes[3]<<24;
}

static uint16_t ReadWaveLE16(const unsigned char* bytes)
{
	return bytes[0] | (uint16_t)bytes[1]<<8;
}

static bool ReadWavFormat(const unsigned char* chunk, size_t length, ScriptWavInfo* info)
{
	if (info->frameSize || length < 16 || ReadWaveLE16(chunk) != 1 || ReadWaveLE16(chunk+14) != 16) return false;
	info->channels = ReadWaveLE16(chunk+2);
	info->sampleRate = ReadWaveLE32(chunk+4);
	if ((info->channels != 1 && info->channels != 2) || info->sampleRate < 8000 || info->sampleRate > 48000)
		return false;
	info->frameSize = info->channels * 2;
	return ReadWaveLE16(chunk+12) == info->frameSize && ReadWaveLE32(chunk+8) == info->sampleRate * info->frameSize;
}

static bool ParseScriptWav(const unsigned char* bytes, size_t size, ScriptWavInfo* info)
{
	if (size < 44 || SDL_memcmp(bytes,"RIFF",4) || SDL_memcmp(bytes+8,"WAVE",4)
		|| ReadWaveLE32(bytes+4) != size-8) return false;
	size_t offset = 12;
	while (size-offset >= 8)
	{
		const unsigned char* header = bytes+offset;
		const unsigned char* chunk = header+8;
		const uint32_t length = ReadWaveLE32(header+4);
		offset += 8;
		if (length > size-offset || (length % 2 && length == size-offset)) return false;
		offset += length + length % 2;
		if (!SDL_memcmp(header,"fmt ",4) && !ReadWavFormat(chunk,length,info)) return false;
		if (!SDL_memcmp(header,"data",4))
		{
			if (!info->frameSize || info->samples || !length || length % info->frameSize) return false;
			info->samples = chunk;
			info->byteCount = length;
		}
	}
	return info->samples && size == offset;
}

static void WriteSoundBE32(unsigned char* bytes, uint32_t value)
{
	bytes[0] = value >> 24;
	bytes[1] = value >> 16;
	bytes[2] = value >> 8;
	bytes[3] = value;
}

static unsigned char* LoadScriptWav(const char* path, bool loop)
{
	enum { EXT_SOUND_HEADER_LENGTH = 64 };
	FSSpec spec;
	short refNum;
	if (FSMakeFSSpec(gDataSpec.vRefNum,gDataSpec.parID,path,&spec) != noErr
		|| FSpOpenDF(&spec,fsRdPerm,&refNum) != noErr)
		return NULL;

	unsigned char* file = NULL;
	long length = 0;
	long readLength = 0;
	if (GetEOF(refNum,&length) == noErr && length >= 44 && length <= kScriptWavLimit)
		file = SDL_malloc(length + EXT_SOUND_HEADER_LENGTH);
	if (file)
	{
		readLength = length;
		if (FSRead(refNum,&readLength,(Ptr)file) != noErr) readLength = 0;
	}
	FSClose(refNum);
	if (!file) return NULL;
	ScriptWavInfo info = {0};
	if (readLength != length || !ParseScriptWav(file,length,&info)
		|| (loop && info.byteCount < 2u * info.frameSize))
	{
		SDL_free(file);
		return NULL;
	}

	// Pomme's buffer command accepts a Macintosh ExtSoundHeader followed by big-endian samples.
	unsigned char* pcm = file+EXT_SOUND_HEADER_LENGTH;
	SDL_memmove(pcm,info.samples,info.byteCount);
	for (uint32_t i=0; i<info.byteCount; i+=2)
	{
		unsigned char low = pcm[i];
		pcm[i] = pcm[i+1];
		pcm[i+1] = low;
	}
	SDL_memset(file,0,EXT_SOUND_HEADER_LENGTH);
	WriteSoundBE32(file+4,info.channels);
	WriteSoundBE32(file+8,info.sampleRate<<16);
	const uint32_t frames = info.byteCount / info.frameSize;
	if (loop) WriteSoundBE32(file+16,frames);
	file[20] = 0xff; // Extended sample encoding.
	file[21] = 60;   // Middle C.
	WriteSoundBE32(file+22,frames);
	file[49] = 16;   // Sample width in bits.
	return file;
}
