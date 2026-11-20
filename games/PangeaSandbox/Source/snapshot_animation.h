#pragma once
#include "snapshot_codec.h"
#include "animation.h"

SnapshotJSON Sandbox_EncodeAnimation(const SandboxActor& actor);
bool Sandbox_DecodeAnimation(const SnapshotJSON& value,const PEModel* model,PEAnimation* animation,
	PEAnimationPlayer* player,char* error,size_t capacity);
bool Sandbox_AnimationSnapshotSource(const SnapshotJSON& value,char* output,size_t capacity);
