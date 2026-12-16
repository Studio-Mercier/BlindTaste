// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "OculusXRAnchorTypesPrivate.h"

EOculusXRSpaceComponentTypeNative ConvertToNativeComponentType(const EOculusXRSpaceComponentType ComponentType)
{
	EOculusXRSpaceComponentTypeNative NativeType = EOculusXRSpaceComponentTypeNative::Max;
	switch (ComponentType)
	{
		case EOculusXRSpaceComponentType::Locatable:
			NativeType = EOculusXRSpaceComponentTypeNative::Locatable;
			break;
		case EOculusXRSpaceComponentType::Sharable:
			NativeType = EOculusXRSpaceComponentTypeNative::Sharable;
			break;
		case EOculusXRSpaceComponentType::Storable:
			NativeType = EOculusXRSpaceComponentTypeNative::Storable;
			break;
		case EOculusXRSpaceComponentType::ScenePlane:
			NativeType = EOculusXRSpaceComponentTypeNative::Bounded2D;
			break;
		case EOculusXRSpaceComponentType::SceneVolume:
			NativeType = EOculusXRSpaceComponentTypeNative::Bounded3D;
			break;
		case EOculusXRSpaceComponentType::SemanticClassification:
			NativeType = EOculusXRSpaceComponentTypeNative::SemanticLabels;
			break;
		case EOculusXRSpaceComponentType::RoomLayout:
			NativeType = EOculusXRSpaceComponentTypeNative::RoomLayout;
			break;
		case EOculusXRSpaceComponentType::SpaceContainer:
			NativeType = EOculusXRSpaceComponentTypeNative::SpaceContainer;
			break;
		case EOculusXRSpaceComponentType::TriangleMesh:
			NativeType = EOculusXRSpaceComponentTypeNative::TriangleMesh;
			break;
		default:;
	}

	return NativeType;
}
