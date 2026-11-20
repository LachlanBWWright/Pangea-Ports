#include "snapshot_animation.h"
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <filesystem>

static const SnapshotJSON& field(const SnapshotJSON& value,const char* name)
{
	static const SnapshotJSON absent;
	if (!value.is_object()) return absent;
	auto entry=value.find(name); return entry==value.end() ? absent : *entry;
}

static bool integer(const SnapshotJSON& value,int minimum,int maximum,int* output)
{
	if (value.is_number_unsigned())
	{
		auto number=value.get<uint64_t>();
		if (number>static_cast<uint64_t>(maximum)) return false;
		*output=static_cast<int>(number); return *output>=minimum;
	}
	if (!value.is_number_integer()) return false;
	auto number=value.get<int64_t>();
	if (number<minimum || number>maximum) return false;
	*output=static_cast<int>(number); return true;
}

static SnapshotJSON encodePose(const PEJointPose& pose)
{
	return {Sandbox_EncodeVector(pose.translation),Sandbox_EncodeVector(pose.rotation),Sandbox_EncodeVector(pose.scale)};
}

static bool decodePose(const SnapshotJSON& value,PEJointPose* pose)
{
	return value.is_array() && value.size()==3 && Sandbox_DecodeVector(value[0],&pose->translation) &&
		Sandbox_DecodeVector(value[1],&pose->rotation) && Sandbox_DecodeVector(value[2],&pose->scale);
}

bool Sandbox_AnimationSnapshotSource(const SnapshotJSON& value,char* output,size_t capacity)
{
	if (!output || !capacity) return false;
	output[0]=0;
	if (!value.is_object() || !value.contains("source")) return true;
	const auto& source=value["source"];
	if (!source.is_string() || !gSession.packaged) return false;
	const auto& path=source.get_ref<const std::string&>();
	return !path.empty() && path.size()<=1023 && path.find('\0')==std::string::npos &&
		PEPackage_Resolve(&gSession.package,path.c_str(),output,capacity);
}

static std::string relativeSource(const SandboxActor& actor)
{
	const char* source=Sandbox_AnimationSource(&actor);
	if (!gSession.packaged || !source || !source[0]) return {};
	std::error_code error;
	auto root=std::filesystem::canonical(gSession.package.root,error);
	if (error) return {};
	auto resolved=std::filesystem::canonical(source,error);
	if (error) return {};
	auto relative=resolved.lexically_relative(root);
	if (relative.empty() || relative.is_absolute() || *relative.begin()=="..") return {};
	std::string path=relative.generic_string(); char checked[1024];
	if (path.size()>1023 || !PEPackage_Resolve(&gSession.package,path.c_str(),checked,sizeof(checked))) return {};
	return path;
}

SnapshotJSON Sandbox_EncodeAnimation(const SandboxActor& actor)
{
	const PEAnimation* animation=nullptr;
	const auto* player=Sandbox_AnimationInfo(&actor,&animation);
	if (!player || !animation) return nullptr;
	SnapshotJSON bones=SnapshotJSON::array(),clips=SnapshotJSON::array(),joints=SnapshotJSON::array();
	SnapshotJSON normals=nullptr,positions=nullptr,poses=SnapshotJSON::array(),blend=SnapshotJSON::array();
	for (int b=0;b<animation->boneCount;b++)
	{
		bones.push_back({{"parent",animation->bones[b].parent},{"bind",encodePose(animation->bones[b].bind)}});
		poses.push_back(encodePose(player->pose[b])); blend.push_back(encodePose(player->blendFrom[b]));
	}
	SnapshotJSON state={{"clip",player->clip},{"time",player->time},{"speed",player->speed},{"loop",player->loop},
		{"playing",player->playing},{"blendDuration",player->blendDuration},{"blendTime",player->blendTime},
		{"pose",std::move(poses)},{"blendFrom",std::move(blend)}};
	state["eventCursor"]=player->eventCursor; state["direction"]=player->direction;
	state["morph"]=player->morph;
	state["marker"]=player->marker; state["pause"]=player->pause; state["droppedEvents"]=player->droppedEvents;
	state["events"]=SnapshotJSON::array();
	for (int e=0;e<player->eventCount;e++) state["events"].push_back({player->events[e].time,player->events[e].type,player->events[e].value});
	std::string source=relativeSource(actor);
	if (!source.empty()) return {{"source",source},{"player",std::move(state)}};
	for (int c=0;c<animation->clipCount;c++)
	{
		const auto& clip=animation->clips[c]; SnapshotJSON tracks=SnapshotJSON::array();
		for (int b=0;b<animation->boneCount;b++)
		{
			SnapshotJSON keys=SnapshotJSON::array();
			for (int k=0;k<clip.tracks[b].count;k++)
			{
				const auto& key=clip.tracks[b].keys[k];
				keys.push_back({{"time",key.time},{"easing",key.easing},{"pose",encodePose(key.pose)}});
			}
			tracks.push_back(std::move(keys));
		}
		SnapshotJSON events=SnapshotJSON::array();
		for (int e=0;e<clip.eventCount;e++) events.push_back({clip.events[e].time,clip.events[e].type,clip.events[e].value});
		clips.push_back({{"name",clip.name},{"duration",clip.duration},{"tracks",std::move(tracks)},{"events",std::move(events)}});
	}
	if (animation->normalJoints) normals=SnapshotJSON::array();
	if (animation->relativePositions) positions=SnapshotJSON::array();
	for (uint32_t v=0;v<animation->vertexCount;v++)
	{
		joints.push_back(animation->joints[v]);
		if (animation->normalJoints) normals.push_back(animation->normalJoints[v]);
		if (animation->relativePositions) positions.push_back(Sandbox_EncodeVector(animation->relativePositions[v]));
	}
	return {{"bones",std::move(bones)},{"clips",std::move(clips)},{"joints",std::move(joints)},
		{"normalJoints",std::move(normals)},{"relativePositions",std::move(positions)},
		{"player",std::move(state)}};
}

static bool decodeEvents(const SnapshotJSON& values,PEAnimationEvent* events,int count)
{
	for (int e=0;e<count;e++)
	{
		int type=0,value=0;
		if (!values[e].is_array() || values[e].size()!=3 || !Sandbox_SnapshotNumber(values[e][0],&events[e].time) ||
			!integer(values[e][1],0,PE_ANIM_PAUSE,&type) || !integer(values[e][2],0,255,&value)) return false;
		events[e].type=static_cast<uint8_t>(type); events[e].value=static_cast<uint8_t>(value);
	}
	return true;
}

static bool decodeClips(const SnapshotJSON& clips,PEAnimation* animation)
{
	if (!clips.is_array() || clips.empty() || clips.size()>PE_ANIMATION_CLIPS) return false;
	animation->clipCount=static_cast<int>(clips.size());
	for (int c=0;c<animation->clipCount;c++)
	{
		const auto& value=clips[c]; auto& clip=animation->clips[c];
		const auto& name=field(value,"name"); const auto& tracks=field(value,"tracks");
		if (!name.is_string() || !tracks.is_array() || tracks.size()!=static_cast<size_t>(animation->boneCount) ||
			!Sandbox_SnapshotNumber(field(value,"duration"),&clip.duration)) return false;
		const auto& text=name.get_ref<const std::string&>();
		if (text.size()>=sizeof(clip.name) || text.find('\0')!=std::string::npos) return false;
		memcpy(clip.name,text.c_str(),text.size()+1);
		const auto& events=field(value,"events");
		if (!events.is_null())
		{
			if (!events.is_array() || events.size()>PE_ANIMATION_EVENTS) return false;
			clip.eventCount=static_cast<int>(events.size());
			if (clip.eventCount) clip.events=static_cast<PEAnimationEvent*>(calloc(clip.eventCount,sizeof(PEAnimationEvent)));
			if ((clip.eventCount && !clip.events) || !decodeEvents(events,clip.events,clip.eventCount)) return false;
		}
		clip.tracks=static_cast<PEAnimationTrack*>(calloc(animation->boneCount,sizeof(PEAnimationTrack)));
		if (!clip.tracks) return false;
		for (int b=0;b<animation->boneCount;b++)
		{
			const auto& keys=tracks[b]; auto& track=clip.tracks[b];
			if (!keys.is_array() || keys.size()>PE_ANIMATION_KEYS) return false;
			track.count=static_cast<int>(keys.size());
			if (track.count) track.keys=static_cast<PEAnimationKey*>(calloc(track.count,sizeof(PEAnimationKey)));
			if (track.count && !track.keys) return false;
			for (int k=0;k<track.count;k++)
			{
				auto& key=track.keys[k];
				if (!Sandbox_SnapshotNumber(field(keys[k],"time"),&key.time) ||
					!integer(field(keys[k],"easing"),0,3,&key.easing) || !decodePose(field(keys[k],"pose"),&key.pose)) return false;
			}
		}
	}
	return true;
}

static bool decodeBindings(const SnapshotJSON& value,const PEModel* model,PEAnimation* animation)
{
	const auto& joints=field(value,"joints"); const auto& normals=field(value,"normalJoints");
	const auto& positions=field(value,"relativePositions");
	if (!joints.is_array() || joints.size()>PE_ANIMATION_VERTICES || !model) return false;
	size_t vertices=0;
	for (int m=0;m<model->meshCount;m++) vertices+=model->meshes[m].vertexCount;
	if (vertices!=joints.size() || (!normals.is_null() && (!normals.is_array() || normals.size()!=vertices)) ||
		(!positions.is_null() && (!positions.is_array() || positions.size()!=vertices))) return false;
	animation->vertexCount=static_cast<uint32_t>(vertices);
	if (!vertices) return true;
	animation->joints=static_cast<uint16_t*>(calloc(vertices,sizeof(uint16_t)));
	if (!normals.is_null()) animation->normalJoints=static_cast<uint16_t*>(calloc(vertices,sizeof(uint16_t)));
	if (!positions.is_null()) animation->relativePositions=static_cast<PEVector*>(calloc(vertices,sizeof(PEVector)));
	if (!animation->joints || (!normals.is_null() && !animation->normalJoints) ||
		(!positions.is_null() && !animation->relativePositions)) return false;
	for (size_t v=0;v<vertices;v++)
	{
		int joint;
		if (!integer(joints[v],0,animation->boneCount-1,&joint)) return false;
		animation->joints[v]=static_cast<uint16_t>(joint);
		if (!normals.is_null())
		{
			if (!integer(normals[v],0,animation->boneCount-1,&joint)) return false;
			animation->normalJoints[v]=static_cast<uint16_t>(joint);
		}
		if (!positions.is_null() && !Sandbox_DecodeVector(positions[v],&animation->relativePositions[v])) return false;
	}
	return true;
}

static bool decodePlayer(const SnapshotJSON& value,const PEAnimation& animation,PEAnimationPlayer* player)
{
	player->direction=1;
	if (!field(value,"morph").is_null())
	{
		if (!field(value,"morph").is_boolean()) return false;
		player->morph=field(value,"morph").get<bool>();
	}
	if (!field(value,"eventCursor").is_null())
	{
		const auto& events=field(value,"events");
		const auto& dropped=field(value,"droppedEvents");
		if (!integer(field(value,"eventCursor"),0,PE_ANIMATION_EVENTS,&player->eventCursor) ||
			!integer(field(value,"direction"),-1,1,&player->direction) || player->direction==0 ||
			!Sandbox_SnapshotNumber(field(value,"marker"),&player->marker) ||
			!Sandbox_SnapshotNumber(field(value,"pause"),&player->pause) ||
			!dropped.is_number_integer() || (dropped.is_number_unsigned() ? dropped.get<uint64_t>()>UINT32_MAX :
				dropped.get<int64_t>()<0 || dropped.get<int64_t>()>UINT32_MAX) || !events.is_array() || events.size()>PE_ANIMATION_EVENT_QUEUE) return false;
		player->droppedEvents=dropped.get<uint32_t>(); player->eventCount=static_cast<int>(events.size());
		if (!decodeEvents(events,player->events,player->eventCount)) return false;
	}
	if (!integer(field(value,"clip"),-1,animation.clipCount-1,&player->clip) ||
		!Sandbox_SnapshotNumber(field(value,"time"),&player->time) || player->time<0 ||
		!Sandbox_SnapshotNumber(field(value,"speed"),&player->speed) || player->speed<0 || player->speed>100 ||
		!Sandbox_SnapshotNumber(field(value,"blendDuration"),&player->blendDuration) || player->blendDuration<0 || player->blendDuration>60 ||
		!Sandbox_SnapshotNumber(field(value,"blendTime"),&player->blendTime) || player->blendTime<0 || player->blendTime>player->blendDuration ||
		!field(value,"loop").is_boolean() || !field(value,"playing").is_boolean()) return false;
	player->loop=field(value,"loop").get<bool>(); player->playing=field(value,"playing").get<bool>();
	if ((player->clip<0 && (player->playing || player->time!=0)) ||
		(player->clip>=0 && player->time>animation.clips[player->clip].duration)) return false;
	if (field(value,"eventCursor").is_null() && player->clip>=0)
	{
		const auto& clip=animation.clips[player->clip];
		while (player->eventCursor<clip.eventCount && clip.events[player->eventCursor].time<=player->time) player->eventCursor++;
	}
	const auto& poses=field(value,"pose"); const auto& blend=field(value,"blendFrom");
	if (!poses.is_array() || !blend.is_array() || poses.size()!=static_cast<size_t>(animation.boneCount) || blend.size()!=poses.size()) return false;
	for (int b=0;b<animation.boneCount;b++)
		if (!decodePose(poses[b],&player->pose[b]) || !decodePose(blend[b],&player->blendFrom[b])) return false;
	return PEAnimationPlayer_Validate(player,&animation);
}

bool Sandbox_DecodeAnimation(const SnapshotJSON& value,const PEModel* model,PEAnimation* animation,
	PEAnimationPlayer* player,char* error,size_t capacity)
{
	*animation={}; *player={};
	if (value.is_null()) return true;
	if (value.is_object() && value.contains("source"))
	{
		char source[1024];
		if (model && Sandbox_AnimationSnapshotSource(value,source,sizeof(source)) &&
			PEAnimation_LoadSkeleton(source,model,animation,error,capacity) &&
			PEAnimation_Validate(animation,error,capacity) && decodePlayer(field(value,"player"),*animation,player)) return true;
		PEAnimation_Dispose(animation); *player={};
		snprintf(error,capacity,"Invalid checkpoint animation source or player state"); return false;
	}
	const auto& bones=field(value,"bones");
	bool valid=bones.is_array() && !bones.empty() && bones.size()<=PE_ANIMATION_BONES;
	if (valid)
	{
		animation->boneCount=static_cast<int>(bones.size());
		for (int b=0;b<animation->boneCount && valid;b++)
			valid=integer(field(bones[b],"parent"),-1,animation->boneCount-1,&animation->bones[b].parent) &&
				decodePose(field(bones[b],"bind"),&animation->bones[b].bind);
	}
	if (valid) valid=decodeClips(field(value,"clips"),animation) && decodeBindings(value,model,animation) &&
		PEAnimation_Validate(animation,error,capacity) && decodePlayer(field(value,"player"),*animation,player);
	if (valid) return true;
	PEAnimation_Dispose(animation); *player={};
	snprintf(error,capacity,"Invalid checkpoint animation rig or player state"); return false;
}
