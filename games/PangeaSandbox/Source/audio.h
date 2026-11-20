#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
struct lua_State;
typedef uint64_t SandboxAudioHandle;
bool Sandbox_AudioLoad(const char* path,SandboxAudioHandle* sound,char* error,size_t capacity);
bool Sandbox_AudioTone(float frequency,float duration,const char* waveform,SandboxAudioHandle* sound,char* error,size_t capacity);
bool Sandbox_AudioPlay(SandboxAudioHandle sound,float volume,bool loop,SandboxAudioHandle* voice,char* error,size_t capacity);
bool Sandbox_AudioVolume(SandboxAudioHandle voice,float volume);
bool Sandbox_AudioStop(SandboxAudioHandle voice);
bool Sandbox_AudioRelease(SandboxAudioHandle sound);
bool Sandbox_AudioPlaying(SandboxAudioHandle voice);
bool Sandbox_AudioMusic(const char* path,float volume,bool loop,SandboxAudioHandle* voice,char* error,size_t capacity);
bool Sandbox_AudioRate(SandboxAudioHandle voice,float rate);
bool Sandbox_AudioListener(int slot,const float position[3],const float forward[3],const float up[3],bool enabled);
bool Sandbox_AudioSpatial(SandboxAudioHandle voice,const float position[3],float minimum,float maximum);
bool Sandbox_AudioSpatialInfo(SandboxAudioHandle voice,float* left,float* right);
void Sandbox_AudioUpdate(void);
void Sandbox_AudioPause(bool paused);
void Sandbox_AudioClear(void);
void Sandbox_AddAudioModule(struct lua_State* lua);
