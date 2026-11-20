#include "sandbox.h"
#include "presentation.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace fs=std::filesystem;

static void write(const fs::path& path,const char* source)
{
	std::ofstream file(path); file<<source; assert(file.good());
}

static void image(const fs::path& path)
{
	unsigned char bytes[34]={}; bytes[2]=2; bytes[12]=2; bytes[14]=2; bytes[16]=32; bytes[17]=0x28;
	for (int i=0;i<4;i++) { bytes[18+i*4]=10; bytes[19+i*4]=20; bytes[20+i*4]=30; bytes[21+i*4]=255; }
	std::ofstream file(path,std::ios::binary); file.write(reinterpret_cast<const char*>(bytes),sizeof(bytes)); assert(file.good());
}

int main(int argc,char** argv)
{
	assert(argc==2 || argc==4); std::error_code error; fs::path original=fs::current_path(error); assert(!error);
	fs::path root=fs::absolute(argv[1],error); assert(!error);
	fs::create_directories(root,error); assert(!error);
	write(root/"package.json",R"({"version":1,"id":"presentation-tests","name":"Presentation tests","entry":"main.lua","tickRate":60,"initialScene":"test","scenes":[{"id":"test","name":"Test","file":"scene.json","controller":"controller"}]})");
	write(root/"controller.lua","return {}");
	write(root/"scene.json",R"({"version":1,"terrain":{"samplesX":2,"samplesZ":2,"sizeX":100,"sizeZ":100,"chunkSize":100,"cellsPerChunk":1,"heights":[0,0,0,0]},"colliders":[],"assets":[]})");
	image(root/"atlas.tga");
	if (argc==4)
	{
		fs::copy_file(argv[2],root/"original.png",fs::copy_options::overwrite_existing,error); assert(!error);
		fs::copy_file(argv[3],root/"original.txt",fs::copy_options::overwrite_existing,error); assert(!error);
		fs::path kerning=fs::path(argv[3]).parent_path()/"font.kerning.txt";
		if (fs::exists(kerning,error)) { fs::copy_file(kerning,root/"original.kerning.txt",fs::copy_options::overwrite_existing,error); assert(!error); }
	}
	write(root/"main.lua",R"lua(
local e=require('engine')
local fonts=require('font_atlas')
local metrics='2 2 fixture\n65 0 0 1 2 0 0 2 2 A\n233 1 0 1 2 0 0 2 2 E\n'
local parsed=assert(fonts.parse(metrics,'Aé 75'))
assert(parsed.kerning[1].amount==-.5 and parsed.glyphs[2].codepoint==233)
assert(not fonts.parse(metrics,'Aé 75\nAé 80'))
assert(not fonts.parse(metrics,string.char(255)..'A 88'))
assert(not fonts.parse((metrics:gsub('233','65'))))
assert(not fonts.parse('0 2 empty'))
assert(not fonts.parse(metrics..'65 0 0 1 2 0 0 2 2 Duplicate'))
local digits=assert(fonts.parse('2 2 digits\n48 0 0 1 2 0 0 1 2 Zero\n52 0 0 2 2 0 0 3 2 Four',nil,{monospacedNumbers=true}))
assert(digits.glyphs[1].advance==3 and digits.glyphs[1].offsetX==.5)
return {onLevelStart=function()
 local image=e.image('atlas.tga'); assert(image.ok,image.message)
 assert(image.width==2 and image.height==2)
 assert(not e.font({id='font',image=image.id,lineHeight=2,glyphs={
  {codepoint=65,x=0,y=0,width=3,height=2,advance=2}}}).ok)
 local font={id='font',image=image.id,lineHeight=2,glyphs={
  {codepoint=65,x=0,y=0,width=1,height=2,advance=2},
  {codepoint=233,x=1,y=0,width=1,height=2,advance=2},
  {codepoint=65533,x=0,y=0,width=1,height=2,advance=1}},
  kerning={{left=65,right=233,amount=-.5}}}
 assert(e.font(font).ok)
 local measured=e.measureText('font','Aé')
 assert(measured.width==3.5 and measured.glyphs==2 and measured.lines==1)
 assert(e.measureText('font','Aé',2).lines==2)
 assert(e.measureText('font',string.char(0xed,0xa0,0x80))==nil)
 assert(not e.releaseImage(image.id).ok)
 font.glyphs[2].codepoint=65; assert(not e.font(font).ok)
 assert(e.measureText('font','Aé').width==3.5,'bad font changed live metrics')
 assert(e.presentation({nodes={
  {type='sprite',id='icon',image=image.id,view=1,x=10,y=20,width=32,height=32},
  {type='billboard',image=image.id,x=50,y=10,z=50,width=10,height=10,depthTest=true},
  {type='text',font='font',text='Aé',width=100,height=20,align='center'},
 }}).ok)
 assert(not e.releaseFont('font').ok)
 assert(not e.presentation({nodes={{type='text',font='font',text=string.char(0xff)}}}).ok)
 assert(not e.releaseFont('font').ok,'invalid presentation changed live references')
 assert(e.presentation({nodes={}}).ok)
 assert(e.releaseFont('font').ok)
 assert(e.releaseImage(image.id).ok)
 local next=e.image('atlas.tga','atlas.tga'); assert(next.ok and next.id~=image.id)
 assert(not e.releaseImage(image.id).ok)
 assert(e.releaseImage(next.id).ok)
 local source=e.worldBytes('original.txt')
 if source.ok then
  local tracking=e.worldBytes('original.kerning.txt')
  local result=fonts.load({id='original',image='original.png',metrics='original.txt',kerning=tracking.ok and 'original.kerning.txt' or nil,monospacedNumbers=true})
  assert(result.ok,result.message)
  local measured=e.measureText('original','Pangea Я')
  assert(measured.width>0 and measured.lines==1 and measured.glyphs==8)
  assert(e.releaseFont('original').ok and e.releaseImage(result.image).ok)
 end
end}
)lua");
	assert(SDL_Init(0)); char message[512]={}; assert(PEAssets_Init(message,sizeof(message)));
	assert(Sandbox_OpenPackage((root/"package.json").string().c_str(),true));
	char entry[256],asset[1024]="";
	assert(PEAssets_PrepareEntry(gSession.package.entry,entry,sizeof(entry),asset,sizeof(asset),message,sizeof(message)));
	PangeaScriptGameInfo game=Sandbox_GameInfo(); assert(PangeaScript_Init(&game)==PANGEA_SCRIPT_OK);
	assert(PangeaScript_SetStartupScript(entry)==PANGEA_SCRIPT_OK && Sandbox_Begin());
	assert(Sandbox_Step(1.f/60)); assert(!gSession.paused); assert(Sandbox_End());
	PangeaScript_Shutdown(); Sandbox_Clear(); PEAssets_Shutdown(); SDL_Quit();
	fs::current_path(original,error); assert(!error); fs::remove_all(root,error); assert(!error);
	puts("Lua image/font/presentation definitions, validation, UTF-8 layout and release lifecycle passed");
}
