#pragma once
#include "snapshot.h"
#include "json.hpp"

using SnapshotJSON=nlohmann::json;
SnapshotJSON Sandbox_EncodeActor(const SandboxActor& actor);
bool Sandbox_DecodeActor(const SnapshotJSON& value,SandboxActor* actor,std::string* model);
SnapshotJSON Sandbox_EncodeVector(PEVector value);
bool Sandbox_DecodeVector(const SnapshotJSON& value,PEVector* output);
bool Sandbox_SnapshotNumber(const SnapshotJSON& value,float* output);
bool Sandbox_SnapshotData(const SnapshotJSON& value,int depth,int* nodes);
