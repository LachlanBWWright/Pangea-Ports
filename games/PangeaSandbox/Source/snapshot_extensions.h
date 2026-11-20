#pragma once
#include "snapshot_codec.h"
#include "camera.h"
#include "attachments.h"
#include "collision_state.h"
#include <vector>
#include <array>
struct SandboxSnapshotExtensions
{
 bool present=false;
 SandboxView views[SANDBOX_VIEWS]={};
 SandboxEnvironment environment={};
 SandboxCollisionLayers layers={};
 std::vector<SandboxTransformState> transforms;
 std::vector<int> parents;
};
SnapshotJSON Sandbox_EncodeExtensions();
bool Sandbox_DecodeExtensions(const SnapshotJSON& root,const SnapshotJSON& actors,SandboxSnapshotExtensions* output);
bool Sandbox_PublishExtensions(const SandboxSnapshotExtensions& state,const PangeaScriptObjectHandle* handles);
bool Sandbox_ValidateSnapshotTransforms(const SandboxSnapshotExtensions& state,const std::vector<SandboxActor>& actors,
 const std::vector<std::array<float,16>>& joints);
