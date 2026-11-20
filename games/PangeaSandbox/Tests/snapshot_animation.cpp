#include "snapshot_animation.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static int failures;
static void check(bool valid,const char* label)
{
	if (!valid) { fprintf(stderr,"FAIL: %s\n",label); failures++; }
}

static SnapshotJSON fixture()
{
	SnapshotJSON pose={{0,0,0},{0,0,0},{1,1,1}};
	SnapshotJSON key={{"time",0},{"easing",0},{"pose",pose}};
	return {{"bones",SnapshotJSON::array({{{"parent",-1},{"bind",pose}}})},
		{"clips",SnapshotJSON::array({{{"name","idle"},{"duration",2},
			{"tracks",SnapshotJSON::array({SnapshotJSON::array({key})})}}})},
		{"joints",{0,0,0}},{"normalJoints",{0,0,0}},
		{"relativePositions",{{0,0,0},{1,0,0},{0,1,0}}},
		{"player",{{"clip",0},{"time",1.25},{"speed",0.5},{"loop",true},{"playing",true},
			{"blendDuration",0.5},{"blendTime",0.25},
			{"pose",SnapshotJSON::array({pose})},{"blendFrom",SnapshotJSON::array({pose})}}}};
}

static void reject(const SnapshotJSON& value,const PEModel* model,const char* label)
{
	PEAnimation animation={}; PEAnimationPlayer player={}; char error[256]={};
	check(!Sandbox_DecodeAnimation(value,model,&animation,&player,error,sizeof(error)),label);
	check(animation.boneCount==0 && animation.clipCount==0 && !animation.joints,"failed decoding releases partial rig");
	check(error[0]!=0,"failed decoding reports a reason"); PEAnimation_Dispose(&animation);
}

int main()
{
	PEMesh mesh={}; mesh.vertexCount=3; PEModel model={}; model.meshCount=1; model.meshes=&mesh;
	PEAnimation animation={}; PEAnimationPlayer player={}; char error[256]={};
	auto value=fixture();
	check(Sandbox_DecodeAnimation(value,&model,&animation,&player,error,sizeof(error)),"complete animation decodes");
	check(animation.boneCount==1 && animation.clipCount==1 && animation.vertexCount==3,"rig dimensions restored");
	check(animation.normalJoints && animation.relativePositions && animation.relativePositions[1].x==1,"optional skin binding restored");
	check(player.clip==0 && player.time==1.25f && player.speed==0.5f && player.loop && player.playing &&
		player.blendDuration==0.5f && player.blendTime==0.25f && player.pose[0].scale.x==1,"exact player state restored");
	PEAnimation_Dispose(&animation);
	value["clips"][0]["events"]={{0.5,PE_ANIM_SET_MARKER,0},{1.5,PE_ANIM_SOUND,7}};
	value["player"]["eventCursor"]=1; value["player"]["direction"]=-1;
	value["player"]["marker"]=0.5; value["player"]["pause"]=0.25;
	value["player"]["droppedEvents"]=2; value["player"]["events"]={{0.5,PE_ANIM_SET_MARKER,0}};
	value["player"]["morph"]=true;
	check(Sandbox_DecodeAnimation(value,&model,&animation,&player,error,sizeof(error)),"event playback checkpoint decodes");
	check(player.eventCursor==1 && player.direction==-1 && player.marker==0.5f && player.pause==0.25f &&
		player.morph && player.droppedEvents==2 && player.eventCount==1 && player.events[0].type==PE_ANIM_SET_MARKER &&
		animation.clips[0].eventCount==2,"event cursor, reverse direction, pause and pending events survive");
	PEAnimation_Dispose(&animation);
	value=fixture();
	value["normalJoints"]=nullptr; value["relativePositions"]=nullptr;
	check(Sandbox_DecodeAnimation(value,&model,&animation,&player,error,sizeof(error)),"optional bindings omitted");
	check(!animation.normalJoints && !animation.relativePositions,"optional bindings remain absent"); PEAnimation_Dispose(&animation);
	check(Sandbox_DecodeAnimation(nullptr,nullptr,&animation,&player,error,sizeof(error)) && animation.boneCount==0,"null rig accepted");
	value=fixture(); value["bones"][0]["parent"]=0; reject(value,&model,"cyclic bone rejected");
	value=fixture(); value["joints"][2]=1; reject(value,&model,"unknown vertex joint rejected");
	value=fixture(); value["normalJoints"][0]=-1; reject(value,&model,"negative normal joint rejected");
	value=fixture(); value["joints"][0]=UINT64_MAX; reject(value,&model,"oversized unsigned joint rejected safely");
	value=fixture(); value["bones"][0]["parent"]=UINT64_MAX; reject(value,&model,"oversized unsigned parent rejected safely");
	value=fixture(); value["clips"][0]["tracks"][0][0]["time"]=3; reject(value,&model,"key beyond duration rejected");
	value=fixture(); value["clips"][0]["tracks"][0].push_back(value["clips"][0]["tracks"][0][0]); reject(value,&model,"duplicate key times rejected");
	value=fixture(); value["player"]["time"]=3; reject(value,&model,"player beyond clip rejected");
	value=fixture(); value["player"]["clip"]=-1; reject(value,&model,"playing without a clip rejected");
	value=fixture(); value["player"]["blendTime"]=1; reject(value,&model,"blend beyond duration rejected");
	value=fixture(); value["player"]["pose"][0][0][0]=1e20; reject(value,&model,"unbounded player pose rejected");
	value=fixture(); value["player"]["pose"]=SnapshotJSON::array(); reject(value,&model,"missing player bone rejected");
	value=fixture(); value.erase("clips"); reject(value,&model,"missing clip field rejected without indexing failure");
	value=fixture(); value["clips"]=7; reject(value,&model,"wrong clip type rejected");
	value=fixture(); value["relativePositions"].erase(value["relativePositions"].begin()); reject(value,&model,"relative binding length mismatch rejected");
	value=fixture(); model.meshes[0].vertexCount=4; reject(value,&model,"model vertex mismatch rejected");
	model.meshes[0].vertexCount=3;
	bool packaged=gSession.packaged; char savedRoot[sizeof(gSession.package.root)];
	memcpy(savedRoot,gSession.package.root,sizeof(savedRoot)); gSession.packaged=true;
	snprintf(gSession.package.root,sizeof(gSession.package.root),".");
	value={{"source","../outside.skeleton"},{"player",fixture()["player"]}};
	char source[1024];
	check(!Sandbox_AnimationSnapshotSource(value,source,sizeof(source)),"asset source cannot escape package root");
	reject(value,&model,"escaped skeleton source rejected");
	value["source"]="inside.skeleton"; reject(value,nullptr,"source-backed animation requires a model");
	value["source"]=7; reject(value,&model,"source requires a string");
	value["source"]=std::string("bad\0source",10); reject(value,&model,"source embedded NUL rejected");
	check(Sandbox_AnimationSnapshotSource(nullptr,source,sizeof(source)) && source[0]==0,"full rig has no source metadata");
	memcpy(gSession.package.root,savedRoot,sizeof(savedRoot)); gSession.packaged=packaged;
	if (!failures) puts("Checkpoint animation codec checks passed"); return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
