// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once
#include "OculusXRAnchorTypes.h"

// Runtime component type codes. These are protocol values, not indices into
// EOculusXRSpaceComponentType, so they must keep the exact numbers below.
enum class EOculusXRSpaceComponentTypeNative : int32
{
	Locatable = 0,
	Storable = 1,
	Sharable = 2,
	Bounded2D = 3,
	Bounded3D = 4,
	SemanticLabels = 5,
	RoomLayout = 6,
	SpaceContainer = 7,
	TriangleMesh = 1000269000,
	Max = 0x7ffffff,
};

enum class EOculusXRSpaceDiscoveryFilterType : int32
{
	None = 0,
	Ids = 2,
	Components = 3,
	Max = 0x7ffffff,
};

struct FOculusXRSpaceDiscoveryFilterHeader
{
	EOculusXRSpaceDiscoveryFilterType Type;
};

struct FOculusXRSpaceDiscoveryFilterIds
{
	EOculusXRSpaceDiscoveryFilterType Type;
	uint32 Count;
	DiscoveryUuidWrapper* Uuids;
};

struct FOculusXRSpaceDiscoveryFilterComponents
{
	EOculusXRSpaceDiscoveryFilterType Type;
	EOculusXRSpaceComponentTypeNative ComponentType;
};

EOculusXRSpaceComponentTypeNative ConvertToNativeComponentType(const EOculusXRSpaceComponentType ComponentType);
