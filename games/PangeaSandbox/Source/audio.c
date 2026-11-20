#include "audio.h"
#include "audio_decode.h"
#include "audio_spatial.h"
#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { SOUND_COUNT=32, VOICE_COUNT=32, FILE_LIMIT=16*1024*1024, PCM_LIMIT=32*1024*1024, TOTAL_LIMIT=64*1024*1024 };
typedef struct { SDL_AudioSpec spec; Uint8* bytes; Uint32 length,generation; } Sound;
typedef struct { SDL_AudioStream* stream; SandboxAudioHandle sound; Uint32 generation,offset; bool loop,ended,spatial; SandboxMusicDecoder* music; SDL_AudioSpec spec; float position[3],minimum,maximum,left,right; } Voice;
static Sound sounds[SOUND_COUNT];
static Voice voices[VOICE_COUNT];
static size_t totalBytes;
static bool paused;

static SandboxAudioHandle handle(int index,Uint32 generation)
{ return ((uint64_t)generation<<8)|(uint64_t)(index+1); }
static SandboxAudioHandle voice_handle(int index,Uint32 generation)
{ return handle(index,generation)|128; }

static int index_of(SandboxAudioHandle value,int count)
{
	unsigned int index=(unsigned int)(value&127);
	return index>0 && index<=(unsigned int)count ? (int)index-1 : -1;
}

static Sound* sound_of(SandboxAudioHandle value)
{
	int index=index_of(value,SOUND_COUNT);
	return !(value&128) && index>=0 && sounds[index].bytes && handle(index,sounds[index].generation)==value ? &sounds[index] : NULL;
}

static Voice* voice_of(SandboxAudioHandle value)
{
	int index=index_of(value,VOICE_COUNT);
	return (value&128) && index>=0 && voices[index].stream && voice_handle(index,voices[index].generation)==value ? &voices[index] : NULL;
}

static bool fail(char* error,size_t capacity,const char* message)
{ if (capacity) SDL_snprintf(error,capacity,"%s",message); return false; }

static Uint32 next(Uint32 generation)
{ return generation>=0x7fffffff ? 0 : generation+1; }

static Uint32 little32(const Uint8* bytes)
{ return (Uint32)bytes[0]|((Uint32)bytes[1]<<8)|((Uint32)bytes[2]<<16)|((Uint32)bytes[3]<<24); }

static bool wav_bounded(const Uint8* bytes,size_t size)
{
	if (memcmp(bytes,"RIFF",4) || memcmp(bytes+8,"WAVE",4) || little32(bytes+4)!=(Uint32)(size-8)) return false;
	bool format=false,data=false;
	for (size_t offset=12;offset+8<=size;)
	{
		Uint32 length=little32(bytes+offset+4);
		if (length>size-offset-8) return false;
		if (!memcmp(bytes+offset,"fmt ",4))
		{
			if (length<16) return false;
			unsigned int encoding=bytes[offset+8]|(bytes[offset+9]<<8);
			format=encoding==1 || encoding==3;
			if (!format) return false;
		}
		if (!memcmp(bytes+offset,"data",4))
		{
			if (!length || length>PCM_LIMIT || length>TOTAL_LIMIT-totalBytes) return false;
			data=true;
		}
		offset+=8+(size_t)length+(length&1);
	}
	return format && data;
}

bool Sandbox_AudioLoad(const char* path,SandboxAudioHandle* output,char* error,size_t capacity)
{
	if (!path || !output) return fail(error,capacity,"Audio load requires a path and output");
	SDL_IOStream* file=SDL_IOFromFile(path,"rb");
	if (!file) return fail(error,capacity,SDL_GetError());
	Sint64 size=SDL_GetIOSize(file);
	if (size<12 || size>FILE_LIMIT) { SDL_CloseIO(file); return fail(error,capacity,"WAV file must contain 12..16777216 bytes"); }
	int slot=0;
	while (slot<SOUND_COUNT && (sounds[slot].bytes || !next(sounds[slot].generation))) slot++;
	if (slot==SOUND_COUNT) { SDL_CloseIO(file); return fail(error,capacity,"Audio sound capacity exhausted"); }
	Uint8* source=SDL_malloc((size_t)size);
	bool valid=source && SDL_ReadIO(file,source,(size_t)size)==(size_t)size;
	SDL_CloseIO(file);
	if (!valid) { SDL_free(source); return fail(error,capacity,"Audio file read failed"); }
	SDL_IOStream* memory=wav_bounded(source,(size_t)size) ? SDL_IOFromConstMem(source,(size_t)size) : NULL;
	SDL_AudioSpec spec; Uint8* bytes=NULL; Uint32 length=0;
	bool decoded=memory ? SDL_LoadWAV_IO(memory,true,&spec,&bytes,&length) : Sandbox_DecodeAudio(source,(size_t)size,&spec,&bytes,&length,SDL_min(PCM_LIMIT,TOTAL_LIMIT-totalBytes));
	SDL_free(source);
	if (!decoded) return fail(error,capacity,"Unsupported, malformed or over-budget WAV, AIFF/AIFC or MP3 audio");
	unsigned int frameBytes=SDL_AUDIO_FRAMESIZE(spec);
	if (!length || !frameBytes || length%frameBytes || length>PCM_LIMIT || length>TOTAL_LIMIT-totalBytes || spec.freq<1 || spec.freq>192000 || spec.channels<1 || spec.channels>8)
	{ SDL_free(bytes); return fail(error,capacity,"Decoded WAV exceeds audio format or memory limits"); }
	Sound* sound=&sounds[slot];
	sound->spec=spec; sound->bytes=bytes; sound->length=length; sound->generation=next(sound->generation);
	totalBytes+=length; *output=handle(slot,sound->generation);
	return true;
}

bool Sandbox_AudioTone(float frequency,float duration,const char* waveform,SandboxAudioHandle* output,char* error,size_t capacity)
{
	if (!output || !waveform || !isfinite(frequency) || frequency<20 || frequency>20000 || !isfinite(duration) || duration<0.01f || duration>10 ||
		(strcmp(waveform,"sine") && strcmp(waveform,"square") && strcmp(waveform,"triangle")))
		return fail(error,capacity,"Tone requires 20..20000 Hz, 0.01..10 seconds and sine, square or triangle waveform");
	int slot=0;
	while (slot<SOUND_COUNT && (sounds[slot].bytes || !next(sounds[slot].generation))) slot++;
	Uint32 frames=(Uint32)(duration*48000),length=frames*sizeof(float);
	if (slot==SOUND_COUNT || length>TOTAL_LIMIT-totalBytes) return fail(error,capacity,"Audio capacity exhausted");
	float* samples=SDL_malloc(length);
	if (!samples) return fail(error,capacity,"Tone allocation failed");
	for (Uint32 i=0;i<frames;i++)
	{
		double phase=fmod((double)i*frequency/48000,1);
		double value=!strcmp(waveform,"sine") ? sin(phase*6.283185307179586) : !strcmp(waveform,"square") ? (phase<0.5 ? 1 : -1) : 1-4*fabs(phase-0.5);
		float envelope=fminf(1,fminf((float)i/240,(float)(frames-1-i)/240));
		samples[i]=(float)value*envelope*0.25f;
	}
	Sound* sound=&sounds[slot];
	sound->spec=(SDL_AudioSpec){.format=SDL_AUDIO_F32,.channels=1,.freq=48000};
	sound->bytes=(Uint8*)samples; sound->length=length; sound->generation=next(sound->generation);
	totalBytes+=length; *output=handle(slot,sound->generation); return true;
}

static bool put_frames(Voice* voice,SDL_AudioStream* stream,const Uint8* bytes,int length,int* written)
{
	SDL_AudioSpec target={.format=SDL_AUDIO_F32,.channels=2,.freq=voice->spec.freq};
	Uint8* converted=NULL; int size=0;
	if (!SDL_ConvertAudioSamples(&voice->spec,bytes,length,&target,&converted,&size)) return false;
	float* pcm=(float*)converted;
	for (int i=0;i<size/(int)sizeof(float);i+=2) { pcm[i]*=voice->left; pcm[i+1]*=voice->right; }
	bool ok=SDL_PutAudioStreamData(stream,converted,size); SDL_free(converted); *written=size; return ok;
}

static void SDLCALL feed_audio(void* userdata,SDL_AudioStream* stream,int additional,int total)
{
	(void)total;
	Voice* voice=userdata;
	Sound* sound=sound_of(voice->sound);
	if (!sound && !voice->music) return;
	while (additional>0)
	{
		if (voice->music)
		{
			Uint8 bytes[8192]; int amount=Sandbox_ReadMusic(voice->music,bytes,sizeof(bytes));
			if (!amount && voice->loop && Sandbox_RewindMusic(voice->music)) amount=Sandbox_ReadMusic(voice->music,bytes,sizeof(bytes));
			if (!amount) { voice->ended=true; SDL_FlushAudioStream(stream); return; }
			int written=0; if (!put_frames(voice,stream,bytes,amount,&written)) return;
			additional-=written; continue;
		}
		if (voice->offset==sound->length)
		{
			if (!voice->loop) { SDL_FlushAudioStream(stream); return; }
			voice->offset=0;
		}
		if (voice->loop && !voice->offset && sound->length<4096)
		{
			Uint8 repeated[4096]; Uint32 amount=(4096/sound->length)*sound->length; int written=0;
			for (Uint32 at=0;at<amount;at+=sound->length) memcpy(repeated+at,sound->bytes,sound->length);
			if (!put_frames(voice,stream,repeated,(int)amount,&written)) return;
			additional-=written; continue;
		}
		Uint32 amount=SDL_min(sound->length-voice->offset,8192u);
		unsigned int frameBytes=SDL_AUDIO_FRAMESIZE(sound->spec);
		amount=SDL_min(sound->length-voice->offset,((amount+frameBytes-1)/frameBytes)*frameBytes);
		int written=0;
		if (!put_frames(voice,stream,sound->bytes+voice->offset,(int)amount,&written)) return;
		voice->offset+=amount; additional-=written;
		if (voice->offset==sound->length && !voice->loop) SDL_FlushAudioStream(stream);
	}
}

bool Sandbox_AudioPlay(SandboxAudioHandle id,float volume,bool loop,SandboxAudioHandle* output,char* error,size_t capacity)
{
	Sound* sound=sound_of(id);
	if (!sound || !output || !isfinite(volume) || volume<0 || volume>1) return fail(error,capacity,"Play requires a current sound and volume in 0..1");
	Sandbox_AudioUpdate();
	int slot=0;
	while (slot<VOICE_COUNT && (voices[slot].stream || !next(voices[slot].generation))) slot++;
	if (slot==VOICE_COUNT) return fail(error,capacity,"Audio voice capacity exhausted");
	if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) return fail(error,capacity,SDL_GetError());
	SDL_AudioSpec target={.format=SDL_AUDIO_F32,.channels=2,.freq=sound->spec.freq};
	SDL_AudioStream* stream=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&target,NULL,NULL);
	if (!stream) return fail(error,capacity,SDL_GetError());
	Voice* voice=&voices[slot]; voice->stream=stream; voice->sound=id; voice->loop=loop; voice->offset=0; voice->generation=next(voice->generation);
	voice->spec=sound->spec; voice->left=1; voice->right=1; voice->spatial=false; voice->ended=false; voice->music=NULL;
	bool ok=SDL_SetAudioStreamGain(stream,volume) && SDL_SetAudioStreamGetCallback(stream,feed_audio,voice);
	if (!paused) ok=ok && SDL_ResumeAudioStreamDevice(stream);
	if (!ok) { SDL_DestroyAudioStream(stream); voice->stream=NULL; return fail(error,capacity,SDL_GetError()); }
	*output=voice_handle(slot,voice->generation); return true;
}

bool Sandbox_AudioVolume(SandboxAudioHandle id,float volume)
{
	Voice* voice=voice_of(id);
	return voice && isfinite(volume) && volume>=0 && volume<=1 && SDL_SetAudioStreamGain(voice->stream,volume);
}

bool Sandbox_AudioMusic(const char* path,float volume,bool loop,SandboxAudioHandle* output,char* error,size_t capacity)
{
	if (!path || !output || !isfinite(volume) || volume<0 || volume>1) return fail(error,capacity,"Music requires a path and volume in 0..1");
	Sandbox_AudioUpdate(); int slot=0;
	while (slot<VOICE_COUNT && (voices[slot].stream || !next(voices[slot].generation))) slot++;
	if (slot==VOICE_COUNT) return fail(error,capacity,"Audio voice capacity exhausted");
	SDL_AudioSpec spec; SandboxMusicDecoder* decoder=Sandbox_OpenMusic(path,&spec);
	if (!decoder) return fail(error,capacity,"Music requires a valid MP3 under 256 MiB");
	if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) { Sandbox_CloseMusic(decoder); return fail(error,capacity,SDL_GetError()); }
	SDL_AudioSpec target={.format=SDL_AUDIO_F32,.channels=2,.freq=spec.freq};
	SDL_AudioStream* stream=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&target,NULL,NULL);
	if (!stream) { Sandbox_CloseMusic(decoder); return fail(error,capacity,SDL_GetError()); }
	Voice* voice=&voices[slot]; Uint32 generation=next(voice->generation);
	*voice=(Voice){.stream=stream,.generation=generation,.music=decoder,.spec=spec,.loop=loop,.left=1,.right=1};
	bool ok=SDL_SetAudioStreamGain(stream,volume) && SDL_SetAudioStreamGetCallback(stream,feed_audio,voice);
	if (!paused) ok=ok && SDL_ResumeAudioStreamDevice(stream);
	if (!ok) { Sandbox_AudioStop(voice_handle(slot,generation)); return fail(error,capacity,SDL_GetError()); }
	*output=voice_handle(slot,generation); return true;
}

bool Sandbox_AudioRate(SandboxAudioHandle id,float rate)
{
	Voice* voice=voice_of(id);
	return voice && isfinite(rate) && rate>=0.125f && rate<=8 && SDL_SetAudioStreamFrequencyRatio(voice->stream,rate);
}

static void spatial_update(Voice* voice)
{
	if (!SDL_LockAudioStream(voice->stream)) return;
	Sandbox_SpatialGains(voice->position,voice->minimum,voice->maximum,&voice->left,&voice->right);
	SDL_UnlockAudioStream(voice->stream);
}

bool Sandbox_AudioListener(int slot,const float position[3],const float forward[3],const float up[3],bool enabled)
{
	if (!Sandbox_SetListener(slot,position,forward,up,enabled)) return false;
	for (int i=0;i<VOICE_COUNT;i++) if (voices[i].stream && voices[i].spatial) spatial_update(&voices[i]);
	return true;
}

bool Sandbox_AudioSpatial(SandboxAudioHandle id,const float position[3],float minimum,float maximum)
{
	Voice* voice=voice_of(id);
	if (!voice || !position || !isfinite(position[0]) || !isfinite(position[1]) || !isfinite(position[2]) ||
		!isfinite(minimum) || !isfinite(maximum) || minimum<0 || maximum<=minimum) return false;
	if (!SDL_LockAudioStream(voice->stream)) return false;
	memcpy(voice->position,position,sizeof(voice->position)); voice->minimum=minimum; voice->maximum=maximum; voice->spatial=true;
	Sandbox_SpatialGains(position,minimum,maximum,&voice->left,&voice->right);
	SDL_UnlockAudioStream(voice->stream); return true;
}

bool Sandbox_AudioSpatialInfo(SandboxAudioHandle id,float* left,float* right)
{
	Voice* voice=voice_of(id); if (!voice || !left || !right || !SDL_LockAudioStream(voice->stream)) return false;
	*left=voice->left; *right=voice->right; SDL_UnlockAudioStream(voice->stream); return true;
}

bool Sandbox_AudioStop(SandboxAudioHandle id)
{
	Voice* voice=voice_of(id);
	if (!voice) return false;
	SDL_DestroyAudioStream(voice->stream); voice->stream=NULL; Sandbox_CloseMusic(voice->music); voice->music=NULL; return true;
}

bool Sandbox_AudioRelease(SandboxAudioHandle id)
{
	Sound* sound=sound_of(id);
	if (!sound) return false;
	for (int i=0;i<VOICE_COUNT;i++) if (voices[i].stream && voices[i].sound==id) Sandbox_AudioStop(voice_handle(i,voices[i].generation));
	totalBytes-=sound->length; SDL_free(sound->bytes); sound->bytes=NULL; sound->length=0; return true;
}

bool Sandbox_AudioPlaying(SandboxAudioHandle id)
{
	Voice* voice=voice_of(id);
	if (!voice || !SDL_LockAudioStream(voice->stream)) return false;
	Sound* sound=sound_of(voice->sound);
	bool queued=SDL_GetAudioStreamAvailable(voice->stream)>0 || SDL_GetAudioStreamQueued(voice->stream)>0;
	bool active=voice->music ? !voice->ended || queued : sound && (voice->loop || voice->offset<sound->length || queued);
	SDL_UnlockAudioStream(voice->stream); return active;
}

void Sandbox_AudioUpdate(void)
{
	for (int i=0;i<VOICE_COUNT;i++)
	{
		Voice* voice=&voices[i];
		if (!voice->stream) continue;
		if ((voice->music || sound_of(voice->sound)) && Sandbox_AudioPlaying(voice_handle(i,voice->generation))) continue;
		Sandbox_AudioStop(voice_handle(i,voice->generation));
	}
}

void Sandbox_AudioPause(bool value)
{
	paused=value;
	for (int i=0;i<VOICE_COUNT;i++) if (voices[i].stream)
	{
		if (paused) SDL_PauseAudioStreamDevice(voices[i].stream);
		else SDL_ResumeAudioStreamDevice(voices[i].stream);
	}
}

void Sandbox_AudioClear(void)
{
	for (int i=0;i<VOICE_COUNT;i++) if (voices[i].stream) Sandbox_AudioStop(voice_handle(i,voices[i].generation));
	for (int i=0;i<SOUND_COUNT;i++) if (sounds[i].bytes) Sandbox_AudioRelease(handle(i,sounds[i].generation));
	paused=false;
	Sandbox_ClearListeners();
}
