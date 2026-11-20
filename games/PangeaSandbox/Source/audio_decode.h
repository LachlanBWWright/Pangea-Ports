#pragma once
#include <SDL3/SDL.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct SandboxMusicDecoder SandboxMusicDecoder;
bool Sandbox_DecodeAudio(const Uint8* source,size_t size,SDL_AudioSpec* spec,Uint8** bytes,Uint32* length,size_t budget);
SandboxMusicDecoder* Sandbox_OpenMusic(const char* path,SDL_AudioSpec* spec);
int Sandbox_ReadMusic(SandboxMusicDecoder* decoder,Uint8* bytes,int capacity);
bool Sandbox_RewindMusic(SandboxMusicDecoder* decoder);
void Sandbox_CloseMusic(SandboxMusicDecoder* decoder);
#ifdef __cplusplus
}
#endif
