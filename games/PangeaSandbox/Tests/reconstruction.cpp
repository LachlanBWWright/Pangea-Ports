#include "sandbox.h"
extern "C" {
#include "input.h"
#include "camera.h"
}
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace fs=std::filesystem;
struct Profile { const char* id; const char* world; const char* model; int players; };
static const Profile profiles[]={
 {"nanosaur","assets/nanosaur/terrain/Level1.ter","games/nanosaur1/models/Level1_Models.3dmf",1},
 {"bugdom","assets/bugdom/terrain/Lawn.ter.rsrc","games/bugdom1/models/Global_Models1.3dmf",1},
 {"bugdom2","assets/bugdom2/terrain/Level1_Garden.ter.rsrc","games/bugdom2/models/Level1_Garden.bg3d",1},
 {"ottomatic","assets/ottoMatic/terrain/EarthFarm.ter.rsrc","games/ottomatic/models/level1_farm.bg3d",1},
 {"cromagrally","assets/croMag/terrain/StoneAge_Desert.ter.rsrc","games/cromagrally/models/desert.bg3d",2},
 {"nanosaur2","assets/nanosaur2/terrain/level1.ter.rsrc","games/nanosaur2/models/global.bg3d",2},
 {"billyfrontier","assets/billyFrontier/terrain/town_duel.ter.rsrc","games/billyfrontier/models/town.bg3d",1},
};
static void stage_file(const fs::path& from,const fs::path& to)
{
 std::error_code error;
 fs::create_directories(to.parent_path(),error); assert(!error);
 fs::copy_file(from,to,fs::copy_options::overwrite_existing,error); assert(!error);
}
static void pad(SDL_EventType type,int player,int source,int value)
{
 SDL_Event event={}; event.type=type;
 if (type==SDL_EVENT_GAMEPAD_AXIS_MOTION) {event.gaxis.which=player;event.gaxis.axis=source;event.gaxis.value=value;}
 else {event.gbutton.which=player;event.gbutton.button=source;}
 Sandbox_InputEvent(&event);
}
static void tick(int count)
{
 for(int i=0;i<count;i++) {
  if(!Sandbox_Step(1.f/60)) { std::fprintf(stderr,"%s\n",gSession.error); assert(false); }
 }
 assert(!gSession.paused);
}
int main(int argc,char** argv)
{
 assert(argc==5);
 const Profile* profile=nullptr;
 for (const auto& candidate:profiles) if (!std::strcmp(candidate.id,argv[2])) profile=&candidate;
 assert(profile);
 fs::path source=argv[1],corpus=argv[3],stage=argv[4];
 std::error_code error; fs::remove_all(stage,error); assert(!error);
 for(const auto& entry:fs::directory_iterator(source/"Data/Packages/Reconstruction/Common"))
  stage_file(entry.path(),stage/entry.path().filename());
 stage_file(source/"Data/Packages/Reconstruction"/profile->id/"package.json",stage/"package.json");
 for (const auto& entry:fs::recursive_directory_iterator(source/"Data/Modules/world"))
  if(entry.is_regular_file()) stage_file(entry.path(),stage/"world"/fs::relative(entry.path(),source/"Data/Modules/world"));
 stage_file(corpus/profile->world,stage/(!std::strcmp(profile->id,"nanosaur") ? "assets/world.ter" : "assets/world.rsrc"));
 fs::path dataFork=corpus/profile->world;
 if (dataFork.extension()==".rsrc") dataFork.replace_extension("");
 if (fs::is_regular_file(dataFork)) stage_file(dataFork,stage/"assets/world.data");
 fs::path tileSet=corpus/profile->world; tileSet.replace_extension(".trt");
 if (fs::is_regular_file(tileSet)) stage_file(tileSet,stage/"assets/world.trt");
 stage_file(corpus/profile->model,stage/(std::string("assets/model")+fs::path(profile->model).extension().string()));
 SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");
 char message[512]={}; assert(SDL_Init(SDL_INIT_VIDEO) && PEAssets_Init(message,sizeof(message)));
 SDL_Window* window=SDL_CreateWindow("Reconstruction acceptance",640,480,SDL_WINDOW_HIDDEN); assert(window);
 gWorld.window=window;
 auto user=fs::absolute(stage/"user").string(); SDL_strlcpy(gSession.userDataRoot,user.c_str(),sizeof(gSession.userDataRoot));
 auto manifest=fs::absolute(stage/"package.json").string();
 assert(Sandbox_OpenPackage(manifest.c_str(),true));
 char entry[256],asset[1024]={};
 assert(PEAssets_PrepareEntry(gSession.package.entry,entry,sizeof(entry),asset,sizeof(asset),message,sizeof(message)));
 auto game=Sandbox_GameInfo(); assert(PangeaScript_Init(&game)==PANGEA_SCRIPT_OK);
 assert(PangeaScript_SetStartupScript(entry)==PANGEA_SCRIPT_OK);
 pad(SDL_EVENT_GAMEPAD_AXIS_MOTION,101,SDL_GAMEPAD_AXIS_LEFTY,0);
 pad(SDL_EVENT_GAMEPAD_AXIS_MOTION,202,SDL_GAMEPAD_AXIS_LEFTY,0);
 if(!Sandbox_Begin()) {std::fprintf(stderr,"%s\n",gSession.error); assert(false);}
 tick(20);
 PEVector start[2]={}; int actors=0;
 for(const auto& actor:gWorld.actors) if(actor.active && actor.model>=0 && actors<profile->players) start[actors++]=actor.position;
 assert(actors==profile->players);
 pad(SDL_EVENT_GAMEPAD_AXIS_MOTION,101,SDL_GAMEPAD_AXIS_LEFTY,-32768);
 pad(SDL_EVENT_GAMEPAD_AXIS_MOTION,101,SDL_GAMEPAD_AXIS_LEFTX,16384);
 pad(SDL_EVENT_GAMEPAD_BUTTON_DOWN,101,SDL_GAMEPAD_BUTTON_SOUTH,0);
 tick(1);
 assert(Sandbox_InputReadPlayer(1,"forward").value==0);
 if(profile->players==2) {
  pad(SDL_EVENT_GAMEPAD_AXIS_MOTION,202,SDL_GAMEPAD_AXIS_LEFTY,-16384);
  pad(SDL_EVENT_GAMEPAD_AXIS_MOTION,202,SDL_GAMEPAD_AXIS_LEFTX,-16384);
  pad(SDL_EVENT_GAMEPAD_BUTTON_DOWN,202,SDL_GAMEPAD_BUTTON_SOUTH,0);
 }
 SDL_Event mouse={}; mouse.type=SDL_EVENT_MOUSE_BUTTON_DOWN; mouse.button.button=1;mouse.button.x=320;mouse.button.y=200; Sandbox_InputEvent(&mouse);
 mouse.type=SDL_EVENT_MOUSE_BUTTON_UP; Sandbox_InputEvent(&mouse);
 tick(100);
 assert(!std::strcmp(gSession.ui.title,"Reconstruction probe passed"));
 actors=0;
 for(const auto& actor:gWorld.actors) if(actor.active && actor.model>=0 && actors<profile->players) {
  float dx=actor.position.x-start[actors].x,dz=actor.position.z-start[actors].z;
  assert(dx*dx+dz*dz>100); actors++;
 }
 if(profile->players==2) assert(gSandboxViews[1].enabled && gSandboxViews[0].width==.5f && gSandboxViews[1].x==.5f);
 assert(Sandbox_End());PangeaScript_Shutdown();Sandbox_Clear();PEAssets_Shutdown();SDL_DestroyWindow(window);SDL_Quit();
 std::printf("%s: actual original world/model, independent input, movement, joint attachment and views passed\n",profile->id);
}
