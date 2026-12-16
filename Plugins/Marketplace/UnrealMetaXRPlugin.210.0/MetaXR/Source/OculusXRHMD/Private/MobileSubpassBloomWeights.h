// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include "CoreMinimal.h"

#ifdef WITH_OCULUS_BRANCH

namespace OculusXR::FastBloomWeights
{
	static constexpr int32 MaxPyramidLevels = 6;
	static constexpr int32 MaxOctaveWeights = MaxPyramidLevels + 1;
	// Reject fits that improve less than 2.5% over zero bloom. The supported
	// geometry matrix through 1/32 remains below this bound; 1/64 does not.
	static constexpr float MaxRelativeResidual = 0.975f;

	enum class ETarget : uint8
	{
		DeferredGaussian,
		StockMobile,
		BroadProduction,
	};

	enum class EKernel : uint8
	{
		CanonicalDualFilter,
		FastBox,
	};

	struct FFitKey
	{
		int32 NumLevels = 0;
		FIntPoint SourceExtent = FIntPoint::ZeroValue;
		// ReferenceExtent maps shader texels back to the allocated scene texture;
		// TargetExtent supplies the visible dimensions used by stock target formulas.
		FIntPoint ReferenceExtent = FIntPoint::ZeroValue;
		FIntPoint TargetExtent = FIntPoint::ZeroValue;
		EKernel Kernel = EKernel::CanonicalDualFilter;
		ETarget Target = ETarget::DeferredGaussian;

		bool operator==(const FFitKey& Other) const
		{
			return NumLevels == Other.NumLevels && SourceExtent == Other.SourceExtent && ReferenceExtent == Other.ReferenceExtent && TargetExtent == Other.TargetExtent && Kernel == Other.Kernel && Target == Other.Target;
		}
	};

	struct FFitResult
	{
		TStaticArray<float, MaxOctaveWeights> Weights{};
		float RelativeResidual = 0.0f;
		bool bValid = false;
	};

	// Ideal interior tap-center variance in reference-buffer pixels. The pyramid
	// uses exact floor-halved extents independently on X and Y.
	FVector2d ComputeOctaveVariance(
		int32 Level,
		FIntPoint SourceExtent,
		FIntPoint ReferenceExtent,
		EKernel Kernel);

	// Fits levels 1..NumLevels. Level zero intentionally remains disabled.
	FFitResult ComputeAnalyticFit(const FFitKey& Key);
} // namespace OculusXR::FastBloomWeights

#endif // WITH_OCULUS_BRANCH
