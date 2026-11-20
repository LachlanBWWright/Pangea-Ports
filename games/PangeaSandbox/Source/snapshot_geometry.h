#pragma once
#include "snapshot_codec.h"

SnapshotJSON Sandbox_EncodeSnapshotModel(const PEModel& model);
bool Sandbox_DecodeSnapshotModel(const SnapshotJSON& value,PEModel* output,char* error,size_t capacity);
SnapshotJSON Sandbox_EncodeMaterialChanges(const PEModel& model,const PEModel& baseline);
bool Sandbox_ApplyMaterialChanges(const SnapshotJSON& value,PEModel* model,char* error,size_t capacity);
