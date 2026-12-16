// @lint-ignore-every LICENSELINT
// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once
#include "OculusXRHMDPrivate.h"

#if OCULUS_HMD_SUPPORTED_PLATFORMS
#include "IStereoLayers.h"

namespace OculusXRHMD
{
	void BuildPokeAHoleMesh(const IStereoLayers::FLayerDesc& LayerDesc, TArray<FVector>& Vertices, TArray<int32>& Triangles, TArray<FVector2D>& UV0);

} // namespace OculusXRHMD

#endif // OCULUS_HMD_SUPPORTED_PLATFORMS
