#include "sandbox.h"
#include <cassert>
#include <cmath>
#include <filesystem>
#include <cstdio>
#include <cstring>

static void ticks(int count)
{
  for (int i=0;i<count;i++) assert(Sandbox_Step(1.f/60));
  assert(!gSession.paused && !gSession.error[0]);
}

static void action(const char* id)
{
  assert(Sandbox_UIAction(id,gSession.generation,gSession.ui.revision)); ticks(1);
}

static SandboxActor* hero()
{
  for (auto& actor:gWorld.actors) if (actor.active && actor.motion==1) return &actor;
  assert(false); return nullptr;
}

static void place(SandboxActor* actor,float x,float z)
{
  PangeaScriptVector3 position={x,24,z},velocity={0,0,0};
  assert(PangeaScript_SetObjectPosition(actor->handle,&position));
  assert(PangeaScript_SetObjectVelocity(actor->handle,&velocity));
}

static bool button(const char* id)
{
  for (int i=0;i<gSession.ui.count;i++) if (!strcmp(gSession.ui.nodes[i].id,id)) return true;
  return false;
}

static void attack_all()
{
  // Stage isolated encounters spatially; native physics and Lua attack/cooldown logic remain active.
  for (int attempt=0;attempt<30;attempt++)
  {
    SandboxActor* enemy=nullptr;
    for (auto& actor:gWorld.actors) if (actor.active && actor.motion==0) { enemy=&actor; break; }
    if (!enemy) return;
    place(hero(),enemy->position.x,enemy->position.z-95);
    gWorld.keys[SDL_SCANCODE_J]=true; ticks(1);
    gWorld.keys[SDL_SCANCODE_J]=false; ticks(35);
    assert(!gSession.ui.modal);
  }
  assert(false);
}

static void collect_signals()
{
  for (int slot=0;slot<SANDBOX_ACTORS;slot++)
  {
    SandboxActor* actor=&gWorld.actors[slot];
    if (!actor->active || actor->motion!=2 || actor->halfExtents.x!=13) continue;
    place(hero(),actor->position.x,actor->position.z); ticks(1);
    assert(!actor->active);
  }
}

int main(int argc,char** argv)
{
  assert(argc==3);
  namespace fs=std::filesystem;
  std::error_code error;
  fs::path user=fs::absolute(argv[2],error); assert(!error);
  fs::remove_all(user,error); assert(!error);
  char message[512]={};
  assert(SDL_Init(0) && PEAssets_Init(message,sizeof(message)));
  SDL_strlcpy(gSession.userDataRoot,user.string().c_str(),sizeof(gSession.userDataRoot));
  assert(Sandbox_OpenPackage(argv[1],true));
  char entry[256],asset[1024]="";
  assert(PEAssets_PrepareEntry(gSession.package.entry,entry,sizeof(entry),asset,sizeof(asset),message,sizeof(message)));
  PangeaScriptGameInfo game=Sandbox_GameInfo();
  assert(PangeaScript_Init(&game)==PANGEA_SCRIPT_OK);
  assert(PangeaScript_SetStartupScript(entry)==PANGEA_SCRIPT_OK && Sandbox_Begin());
  action("options"); action("assist"); action("assist"); action("back"); action("play");
  assert(gSession.currentScene==1);
  ticks(100); float x=hero()->position.x;
  gWorld.keys[SDL_SCANCODE_D]=true; ticks(20); gWorld.keys[SDL_SCANCODE_D]=false;
  assert(hero()->position.x>x+50);
  action("pause"); double time=gSession.levelTime; ticks(30); assert(time==gSession.levelTime);
  action("resume");
  place(hero(),820,820); ticks(1); assert(gSession.currentScene==1);
  SandboxActor* sentinel=nullptr;
  for (auto& actor:gWorld.actors) if (actor.active && actor.motion==0) { sentinel=&actor; break; }
  assert(sentinel);
  place(sentinel,460,300); place(hero(),380,300);
  gWorld.keys[SDL_SCANCODE_J]=true; ticks(1); gWorld.keys[SDL_SCANCODE_J]=false;
  assert(sentinel->active); // A pulse cannot cross the separating wall.
  place(sentinel,700,500); ticks(40);
  place(hero(),700,480); ticks(900);
  assert(gSession.ui.modal && button("lost"));
  action("restart"); assert(!gSession.ui.modal);
  for (int stage=0;stage<3;stage++)
  {
    attack_all(); collect_signals(); place(hero(),820,820); ticks(1);
    assert(gSession.currentScene==2 && gSession.ui.modal);
    if (stage<2) action("again");
  }
  assert(!strcmp(gSession.ui.title,"SIGNAL restored"));
  action("home"); assert(button("continue")); action("continue");
  int enemies=0; for (const auto& actor:gWorld.actors) if (actor.active && actor.motion==0) enemies++;
  assert(enemies==4);
  assert(Sandbox_End()); PangeaScript_Shutdown(); Sandbox_Clear(); PEAssets_Shutdown(); SDL_Quit();
  assert(fs::exists(user)); fs::remove_all(user,error); assert(!error);
  puts("Native Lua campaign: movement, options, pause, AI damage/death, restart, pulse combat, objectives, three stages, victory and persisted continue passed");
}
