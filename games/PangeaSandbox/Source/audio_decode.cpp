#include "audio_decode.h"
#include "PommeSound.h"
#include <cmath>
#include <cstring>
#include <exception>
#include <new>
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_STATIC
#include "../../Nanosaur2-Android/extern/Pomme/src/SoundFormats/minimp3.h"

struct SandboxMusicDecoder
{
 SDL_IOStream* file=nullptr;
 mp3dec_t decoder{};
 Uint8 input[32768]{};
 size_t available=0;
 short pcm[MINIMP3_MAX_SAMPLES_PER_FRAME]{};
 int pending=0,offset=0,channels=0,rate=0;
 bool eof=false,failed=false;
};

static Uint32 be32(const Uint8* p)
{ return (Uint32(p[0])<<24)|(Uint32(p[1])<<16)|(Uint32(p[2])<<8)|p[3]; }
static unsigned be16(const Uint8* p) { return (unsigned(p[0])<<8)|p[1]; }

static bool aiff(const Uint8* source,size_t size,SDL_AudioSpec* spec,Uint8** bytes,Uint32* length,size_t budget)
{
 if (size<12 || memcmp(source,"FORM",4) || be32(source+4)!=size-8 ||
     (memcmp(source+8,"AIFF",4) && memcmp(source+8,"AIFC",4))) return false;
 const Uint8 *comm=nullptr,*pcm=nullptr; size_t commSize=0,pcmSize=0;
 for (size_t at=12;at+8<=size;)
 {
  size_t n=be32(source+at+4); if (n>size-at-8) return false;
  if (!memcmp(source+at,"COMM",4)) { if (comm) return false; comm=source+at+8; commSize=n; }
  if (!memcmp(source+at,"SSND",4))
  {
   if (pcm || n<8) return false;
   size_t offset=be32(source+at+8); if (offset>n-8) return false;
   pcm=source+at+16+offset; pcmSize=n-8-offset;
  }
  at+=8+n+(n&1);
 }
 bool compressed=!memcmp(source+8,"AIFC",4);
 if (!comm || !pcm || commSize<(compressed ? 22u : 18u)) return false;
 unsigned channels=be16(comm),bits=be16(comm+6),exponent=be16(comm+8);
 double mantissa=double(be32(comm+10))*4294967296.0+be32(comm+14);
 double rate=std::ldexp(mantissa,int(exponent&32767)-16383-63);
 if ((exponent&32768) || !std::isfinite(rate) || rate<1 || rate>192000 || channels<1 || channels>8) return false;
 Uint32 codec=compressed ? be32(comm+18) : 0x4e4f4e45;
 bool raw=codec==0x4e4f4e45 || codec==0x74776f73 || codec==0x736f7774 || codec==0x72617720;
 size_t output=0;
 try
 {
  if (raw)
  {
   if (bits!=8 && bits!=16 && bits!=24 && bits!=32) return false;
   size_t frame=channels*(bits/8),frames=be32(comm+2);
   if (!frames || frames>budget/frame || frames>pcmSize/frame) return false;
   output=frames*frame;
   *bytes=static_cast<Uint8*>(SDL_malloc(output)); if (!*bytes) return false;
   memcpy(*bytes,pcm,output);
   if (bits==8 && codec!=0x72617720) for (size_t i=0;i<output;i++) (*bytes)[i]^=128;
   if (bits==24)
   {
    SDL_free(*bytes); *bytes=nullptr;
    if (frames>budget/(channels*4)) return false;
    output=frames*channels*4; *bytes=static_cast<Uint8*>(SDL_malloc(output)); if (!*bytes) return false;
    for (size_t i=0;i<frames*channels;i++)
    {
     Uint32 v=codec==0x736f7774 ? Uint32(pcm[i*3])|(Uint32(pcm[i*3+1])<<8)|(Uint32(pcm[i*3+2])<<16) : (Uint32(pcm[i*3])<<16)|(Uint32(pcm[i*3+1])<<8)|pcm[i*3+2];
     Sint32 sample=Sint32(v<<8); memcpy(*bytes+i*4,&sample,4);
    }
    spec->format=SDL_AUDIO_S32;
   }
   else spec->format=bits==8 ? SDL_AUDIO_U8 : bits==16 ? (codec==0x736f7774 ? SDL_AUDIO_S16LE : SDL_AUDIO_S16BE) : (codec==0x736f7774 ? SDL_AUDIO_S32LE : SDL_AUDIO_S32BE);
  }
  else
  {
   auto decoder=Pomme::Sound::GetCodec(codec); if (!decoder) return false;
   size_t packet=channels*decoder->BytesPerPacket();
   size_t packets=be32(comm+2),samples=channels*decoder->SamplesPerPacket();
   if (!packets || packets>pcmSize/packet || packets>budget/(samples*2)) return false;
   output=packets*samples*2; *bytes=static_cast<Uint8*>(SDL_malloc(output)); if (!*bytes) return false;
   decoder->Decode(int(channels),std::span<const char>(reinterpret_cast<const char*>(pcm),packets*packet),std::span<char>(reinterpret_cast<char*>(*bytes),output));
   spec->format=SDL_AUDIO_S16;
  }
 }
 catch (const std::exception&) { SDL_free(*bytes); *bytes=nullptr; return false; }
 spec->channels=int(channels); spec->freq=int(std::round(rate)); *length=Uint32(output); return true;
}

static int decode_frame(SandboxMusicDecoder* d)
{
 while (!d->failed)
 {
  if (!d->eof && d->available<sizeof(d->input))
  {
   size_t n=SDL_ReadIO(d->file,d->input+d->available,sizeof(d->input)-d->available);
   d->available+=n; if (!n) d->eof=true;
  }
  if (!d->available) return 0;
  mp3dec_frame_info_t info{};
  int frames=mp3dec_decode_frame(&d->decoder,d->input,int(d->available),d->pcm,&info);
  if (info.frame_bytes<=0) { d->failed=true; return 0; }
  d->available-=size_t(info.frame_bytes); memmove(d->input,d->input+info.frame_bytes,d->available);
  if (!frames) continue;
  if ((d->channels && (d->channels!=info.channels || d->rate!=info.hz)) || info.channels<1 || info.channels>2 || info.hz<8000 || info.hz>192000) { d->failed=true; return 0; }
  d->channels=info.channels; d->rate=info.hz; d->offset=0; d->pending=frames*info.channels*int(sizeof(short)); return d->pending;
 }
 return 0;
}

extern "C" SandboxMusicDecoder* Sandbox_OpenMusic(const char* path,SDL_AudioSpec* spec)
{
 auto* d=new(std::nothrow) SandboxMusicDecoder; if (!d) return nullptr;
 d->file=SDL_IOFromFile(path,"rb");
 mp3dec_init(&d->decoder);
 if (!d->file || SDL_GetIOSize(d->file)<1 || SDL_GetIOSize(d->file)>256*1024*1024 || !decode_frame(d)) { Sandbox_CloseMusic(d); return nullptr; }
 *spec={SDL_AUDIO_S16,d->channels,d->rate}; return d;
}
extern "C" int Sandbox_ReadMusic(SandboxMusicDecoder* d,Uint8* bytes,int capacity)
{
 int copied=0;
 while (copied<capacity)
 {
  if (!d->pending && !decode_frame(d)) break;
  int n=SDL_min(d->pending,capacity-copied); memcpy(bytes+copied,reinterpret_cast<Uint8*>(d->pcm)+d->offset,size_t(n));
  d->offset+=n; d->pending-=n; copied+=n;
 }
 return copied;
}
extern "C" bool Sandbox_RewindMusic(SandboxMusicDecoder* d)
{
 if (SDL_SeekIO(d->file,0,SDL_IO_SEEK_SET)<0) return false;
 mp3dec_init(&d->decoder); d->available=0; d->pending=0; d->offset=0; d->eof=false; d->failed=false; return true;
}
extern "C" void Sandbox_CloseMusic(SandboxMusicDecoder* d)
{ if (d) { if (d->file) SDL_CloseIO(d->file); delete d; } }

extern "C" bool Sandbox_DecodeAudio(const Uint8* source,size_t size,SDL_AudioSpec* spec,Uint8** bytes,Uint32* length,size_t budget)
{
 *bytes=nullptr; *length=0;
 if (size>=4 && !memcmp(source,"FORM",4)) return aiff(source,size,spec,bytes,length,budget);
 SandboxMusicDecoder d; d.file=SDL_IOFromConstMem(source,size); if (!d.file) return false;
 bool valid=true;
 while (decode_frame(&d))
 {
  size_t total=size_t(*length)+size_t(d.pending);
  if (total>budget) { valid=false; break; }
  auto* grown=static_cast<Uint8*>(SDL_realloc(*bytes,total));
  if (!grown) { valid=false; break; }
  *bytes=grown; memcpy(*bytes+*length,d.pcm,size_t(d.pending)); *length=Uint32(total); d.pending=0;
 }
 SDL_CloseIO(d.file);
 if (!valid || !*length || d.failed) { SDL_free(*bytes); *bytes=nullptr; *length=0; return false; }
 *spec={SDL_AUDIO_S16,d.channels,d.rate}; return true;
}
