#include "audio.h"
#include "audio_decode.h"
#include <SDL3/SDL.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void fixture(const char* path,bool malformed)
{
	unsigned char wav[48]={ 'R','I','F','F',40,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,1,0,
		0x80,0xbb,0,0,0,0x77,1,0,2,0,16,0,'d','a','t','a',4,0,0,0,0,0,0,0 };
	if (malformed) wav[43]=127;
	FILE* file=fopen(path,"wb"); assert(file);
	assert(fwrite(wav,1,sizeof(wav),file)==sizeof(wav)); assert(!fclose(file));
}

static void large_fixture(const char* path,unsigned int size)
{
	fixture(path,false);
	FILE* file=fopen(path,"r+b"); assert(file);
	unsigned int lengths[2]={size-8,size-44};
	for (int field=0;field<2;field++)
	{
		unsigned char bytes[4];
		for (int i=0;i<4;i++) bytes[i]=(unsigned char)(lengths[field]>>(i*8));
		assert(!fseek(file,field ? 40 : 4,SEEK_SET)); assert(fwrite(bytes,1,4,file)==4);
	}
	assert(!fseek(file,size-1,SEEK_SET)); assert(fputc(0,file)!=EOF); assert(!fclose(file));
}

static void spatial_test(SandboxAudioHandle voice)
{
	float origin[3]={0,0,0},forward[3]={0,0,-1},up[3]={0,1,0},right[3]={10,0,0},left[3]={-10,0,0};
	float l=0,r=0;
	assert(Sandbox_AudioListener(1,NULL,NULL,NULL,false));
	assert(Sandbox_AudioListener(0,origin,forward,up,true));
	assert(!Sandbox_AudioListener(4,origin,forward,up,true));
	assert(!Sandbox_AudioListener(0,origin,forward,forward,true));
	assert(Sandbox_AudioSpatial(voice,right,1,20));
	assert(Sandbox_AudioSpatialInfo(voice,&l,&r) && l<0.001f && r>0.5f);
	assert(Sandbox_AudioSpatial(voice,left,1,20));
	assert(Sandbox_AudioSpatialInfo(voice,&l,&r) && r<0.001f && l>0.5f);
	assert(!Sandbox_AudioSpatial(voice,right,20,1));
	assert(Sandbox_AudioListener(1,left,forward,up,true));
	assert(Sandbox_AudioSpatialInfo(voice,&l,&r) && l==1 && r==1);
	assert(Sandbox_AudioRate(voice,0.5f) && Sandbox_AudioRate(voice,2));
	assert(!Sandbox_AudioRate(voice,NAN) && !Sandbox_AudioRate(voice,0));
}

static SDL_EnumerationResult SDLCALL original_effect(void* userdata,const char* directory,const char* name)
{
	if (!strstr(name,".aiff")) return SDL_ENUM_CONTINUE;
	char path[2048],error[256]; SandboxAudioHandle sound=0;
	SDL_snprintf(path,sizeof(path),"%s%s",directory,name);
	if (!Sandbox_AudioLoad(path,&sound,error,sizeof(error))) { fprintf(stderr,"%s: %s\n",path,error); return SDL_ENUM_FAILURE; }
	assert(Sandbox_AudioRelease(sound)); (*(int*)userdata)++; return SDL_ENUM_CONTINUE;
}

static void original_assets(const char* root)
{
	char path[2048],error[256]; SandboxAudioHandle sound=0,voice=0;
	SDL_snprintf(path,sizeof(path),"%s/Audio/Main/LaserBeam.aiff",root);
	assert(Sandbox_AudioLoad(path,&sound,error,sizeof(error)));
	assert(Sandbox_AudioPlay(sound,0.5f,true,&voice,error,sizeof(error)));
	spatial_test(voice); assert(Sandbox_AudioRelease(sound));
	SDL_snprintf(path,sizeof(path),"%s/Audio/Narration/story1.mp3",root);
	assert(Sandbox_AudioLoad(path,&sound,error,sizeof(error)));
	assert(Sandbox_AudioRelease(sound));
	assert(Sandbox_AudioMusic(path,0.5f,true,&voice,error,sizeof(error)));
	spatial_test(voice); Sandbox_AudioPause(true); SDL_Delay(20);
	assert(Sandbox_AudioPlaying(voice)); Sandbox_AudioPause(false);
	SDL_Delay(100); assert(Sandbox_AudioPlaying(voice));
	assert(Sandbox_AudioStop(voice)); assert(!Sandbox_AudioRate(voice,1));
	SDL_snprintf(path,sizeof(path),"%s/Audio/Main",root); int count=0;
	assert(SDL_EnumerateDirectory(path,original_effect,&count) && count>30);
}

static void decoder_test(void)
{
	Uint8 aiff[58]={'F','O','R','M',0,0,0,50,'A','I','F','F','C','O','M','M',0,0,0,18,
		0,1,0,0,0,2,0,16,0x40,0x0e,0xac,0x44,0,0,0,0,0,0,
		'S','S','N','D',0,0,0,12,0,0,0,0,0,0,0,0,0x7f,0xff,0x80,0};
	SDL_AudioSpec spec; Uint8* bytes=NULL; Uint32 length=0;
	assert(Sandbox_DecodeAudio(aiff,sizeof(aiff),&spec,&bytes,&length,1024));
	assert(spec.channels==1 && spec.freq==44100 && spec.format==SDL_AUDIO_S16BE && length==4);
	assert(bytes[0]==0x7f && bytes[1]==0xff && bytes[2]==0x80 && bytes[3]==0); SDL_free(bytes);
	assert(!Sandbox_DecodeAudio(aiff,sizeof(aiff),&spec,&bytes,&length,2));
	aiff[25]=255; assert(!Sandbox_DecodeAudio(aiff,sizeof(aiff),&spec,&bytes,&length,1024));
	aiff[25]=2; aiff[45]=255; assert(!Sandbox_DecodeAudio(aiff,sizeof(aiff),&spec,&bytes,&length,1024));
}

int main(int argc,char** argv)
{
	assert(argc==2 || argc==3);
	assert(SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy"));
	assert(SDL_Init(0));
	decoder_test();
	char error[256]; SandboxAudioHandle sound=0,voice=0,nextSound=0;
	fixture(argv[1],true);
	assert(!Sandbox_AudioLoad(argv[1],&sound,error,sizeof(error)));
	fixture(argv[1],false);
	assert(Sandbox_AudioLoad(argv[1],&sound,error,sizeof(error)));
	assert(!Sandbox_AudioPlay(sound,NAN,false,&voice,error,sizeof(error)));
	assert(!Sandbox_AudioPlay(sound,-1,false,&voice,error,sizeof(error)));
	assert(!Sandbox_AudioPlay(sound,1.1f,false,&voice,error,sizeof(error)));
	assert(Sandbox_AudioPlay(sound,0.2f,true,&voice,error,sizeof(error)));
	spatial_test(voice);
	assert(voice!=sound && Sandbox_AudioPlaying(voice));
	assert(!Sandbox_AudioRelease(voice) && !Sandbox_AudioStop(sound));
	assert(Sandbox_AudioVolume(voice,0)); assert(!Sandbox_AudioVolume(voice,INFINITY));
	Sandbox_AudioPause(true); Sandbox_AudioUpdate();
	assert(Sandbox_AudioPlaying(voice));
	Sandbox_AudioPause(false); SDL_Delay(30); Sandbox_AudioUpdate();
	assert(Sandbox_AudioPlaying(voice));
	assert(Sandbox_AudioRelease(sound));
	assert(!Sandbox_AudioPlaying(voice) && !Sandbox_AudioStop(voice));
	assert(Sandbox_AudioLoad(argv[1],&nextSound,error,sizeof(error)) && nextSound!=sound);
	assert(!Sandbox_AudioPlay(sound,1,false,&voice,error,sizeof(error)));
	assert(Sandbox_AudioRelease(nextSound));
	assert(!Sandbox_AudioTone(0,1,"sine",&sound,error,sizeof(error)));
	assert(!Sandbox_AudioTone(440,INFINITY,"sine",&sound,error,sizeof(error)));
	assert(!Sandbox_AudioTone(440,1,"invalid",&sound,error,sizeof(error)));
	assert(Sandbox_AudioTone(440,0.03f,"sine",&sound,error,sizeof(error)));
	assert(Sandbox_AudioPlay(sound,1,false,&voice,error,sizeof(error)));
	SDL_Delay(120); Sandbox_AudioUpdate(); assert(!Sandbox_AudioPlaying(voice));
	Sandbox_AudioClear(); assert(!Sandbox_AudioRelease(sound));
	SandboxAudioHandle sounds[32];
	for (int i=0;i<32;i++) assert(Sandbox_AudioTone(440,0.1f,"triangle",&sounds[i],error,sizeof(error)));
	assert(!Sandbox_AudioTone(440,0.1f,"square",&sound,error,sizeof(error)));
	SandboxAudioHandle voices[32];
	for (int i=0;i<32;i++) assert(Sandbox_AudioPlay(sounds[0],0.1f,true,&voices[i],error,sizeof(error)));
	assert(!Sandbox_AudioPlay(sounds[0],1,true,&voice,error,sizeof(error)));
	assert(Sandbox_AudioRelease(sounds[0]));
	for (int i=0;i<32;i++) assert(!Sandbox_AudioPlaying(voices[i]));
	Sandbox_AudioClear();
	large_fixture(argv[1],17*1024*1024);
	assert(!Sandbox_AudioLoad(argv[1],&sound,error,sizeof(error)));
	large_fixture(argv[1],16*1024*1024);
	for (int i=0;i<4;i++) assert(Sandbox_AudioLoad(argv[1],&sounds[i],error,sizeof(error)));
	assert(!Sandbox_AudioLoad(argv[1],&sound,error,sizeof(error)));
	assert(Sandbox_AudioRelease(sounds[0]));
	assert(Sandbox_AudioLoad(argv[1],&sound,error,sizeof(error)));
	Sandbox_AudioClear();
	if (argc==3) original_assets(argv[2]);
	Sandbox_AudioClear(); Sandbox_AudioClear(); SDL_Quit();
	assert(!remove(argv[1]));
	return 0;
}
