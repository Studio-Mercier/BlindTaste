// @lint-ignore-every LICENSELINT
// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once
#include "GameFramework/WorldSettings.h"
#include "IOculusXRHMDModule.h"
#include "OculusXRFunctionLibrary.h"
#include "OculusXRPassthroughLayerShapes.h"
#include "StereoRendering.h"
#include "HAL/RunnableThread.h"
#include "RHI.h"
#include <functional>

#if OCULUS_HMD_SUPPORTED_PLATFORMS
#define OCULUS_HMD_SUPPORTED_PLATFORMS_D3D11 PLATFORM_WINDOWS
#define OCULUS_HMD_SUPPORTED_PLATFORMS_D3D12 PLATFORM_WINDOWS
#define OCULUS_HMD_SUPPORTED_PLATFORMS_VULKAN (PLATFORM_WINDOWS || PLATFORM_ANDROID)
#else
#define OCULUS_HMD_SUPPORTED_PLATFORMS_D3D11 0
#define OCULUS_HMD_SUPPORTED_PLATFORMS_D3D12 0
#define OCULUS_HMD_SUPPORTED_PLATFORMS_VULKAN 0
#endif // OCULUS_HMD_SUPPORTED_PLATFORMS

//-------------------------------------------------------------------------------------------------
// Utility functions
//-------------------------------------------------------------------------------------------------

namespace OculusXRHMD
{
#if OCULUS_HMD_SUPPORTED_PLATFORMS
	struct FPose
	{
		FQuat Orientation;
		FVector Position;

		FPose()
			: Orientation(EForceInit::ForceInit)
			, Position(EForceInit::ForceInit)
		{
		}

		FPose(const FQuat& InOrientation, const FVector& InPosition)
			: Orientation(InOrientation), Position(InPosition) {}

		FPose Inverse() const
		{
			FQuat InvOrientation = Orientation.Inverse();
			FVector InvPosition = InvOrientation.RotateVector(-Position);
			return FPose(InvOrientation, InvPosition);
		}

		FPose operator*(const FPose& other) const
		{
			return FPose(Orientation * other.Orientation, Orientation.RotateVector(other.Position) + Position);
		}
	};
#endif // OCULUS_HMD_SUPPORTED_PLATFORMS

	/** Check currently executing from Game thread */
	OCULUSXRHMD_API bool InGameThread();

	FORCEINLINE void CheckInGameThread()
	{
#if DO_CHECK
		check(InGameThread());
#endif
	}

	/** Check currently executing from physical Render thread */
	OCULUSXRHMD_API bool InRenderThread();

	/** Check currently executing from Render thread timeline */
	OCULUSXRHMD_API bool InRenderThread(FRHICommandListImmediate& RHICmdList);

	FORCEINLINE void CheckInRenderThread()
	{
#if DO_CHECK
		check(InRenderThread());
#endif
	}

	FORCEINLINE void CheckInRenderThread(FRHICommandListImmediate& RHICmdList)
	{
#if DO_CHECK
		check(InRenderThread(RHICmdList));
#endif
	}

	FORCEINLINE void CheckInRenderThread(FRDGBuilder& RDGBuilder)
	{
		// If you have an RDG Builder, you are definitely in the render thread
	}

	/** Check currently executing from physical RHI thread */
	OCULUSXRHMD_API bool InRHIThread();

	/** Check currently executing from RHI thread timeline */
	OCULUSXRHMD_API bool InRHIThread(FRHICommandListImmediate& RHICmdList);

	FORCEINLINE void CheckInRHIThread()
	{
#if DO_CHECK
		check(InRHIThread());
#endif
	}

	FORCEINLINE void CheckInRHIThread(FRHICommandListImmediate& RHICmdList)
	{
#if DO_CHECK
		check(InRHIThread(RHICmdList));
#endif
	}

	FORCEINLINE bool GetUnitScaleFactorFromSettings(UWorld* World, float& outWorldToMeters)
	{
		if (IsValid(World))
		{
			const auto* WorldSettings = World->GetWorldSettings();
			if (IsValid(WorldSettings))
			{
				outWorldToMeters = WorldSettings->WorldToMeters;
				return true;
			}
		}
		return false;
	}

} // namespace OculusXRHMD
